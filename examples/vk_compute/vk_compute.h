// SPDX-License-Identifier: Apache-2.0
// Runs a compute shader on any Vulkan driver, without a window: also on the software one (lavapipe), so on a PC without a GPU, in a test, in CI (docs/13-testing.md 13.1).
//   apt install libvulkan-dev mesa-vulkan-drivers glslang-tools      VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd*.json picks the software driver
// Usage:  VkCompute vk;  auto b = vk.buffer(bytes);  vk.run(spirv_words, {b0, b1}, push, push_bytes, groups);  then read b.data
#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct VkCompute {
    struct Buffer { VkBuffer buffer; VkDeviceMemory memory; void* data; VkDeviceSize size; VkDeviceAddress address; };
    VkInstance instance; VkPhysicalDevice gpu; VkDevice device; VkQueue queue; uint32_t family = 0; VkCommandPool pool;
    char name[256];
    static void must(VkResult r, const char* what) { if (r != VK_SUCCESS) { std::printf("%s: %d\n", what, r); std::exit(77); } }   // (77: "left out", for test scripts)
    VkCompute() {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_2;
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ii.pApplicationInfo = &app;
        must(vkCreateInstance(&ii, nullptr, &instance), "vkCreateInstance");
        uint32_t n = 1;
        const VkResult r = vkEnumeratePhysicalDevices(instance, &n, &gpu);
        if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !n) must(VK_ERROR_INITIALIZATION_FAILED, "no Vulkan device");
        VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(gpu, &p); std::snprintf(name, sizeof name, "%s", p.deviceName);
        n = 16; VkQueueFamilyProperties q[16]; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, q);
        while (family < n && !(q[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) family++;
        const float one = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueFamilyIndex = family, qi.queueCount = 1, qi.pQueuePriorities = &one;
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}; VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2}; f.pNext = &f12;
        vkGetPhysicalDeviceFeatures2(gpu, &f);                                     // (everything it has)
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; di.pNext = &f, di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi;
        must(vkCreateDevice(gpu, &di, nullptr, &device), "vkCreateDevice");
        vkGetDeviceQueue(device, family, 0, &queue);
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; ci.queueFamilyIndex = family;
        must(vkCreateCommandPool(device, &ci, nullptr, &pool), "vkCreateCommandPool");
    }
    Buffer buffer(VkDeviceSize size) {
        Buffer b{}; b.size = size;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bi.size = size;
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
        must(vkCreateBuffer(device, &bi, nullptr, &b.buffer), "vkCreateBuffer");
        VkMemoryRequirements mr; vkGetBufferMemoryRequirements(device, b.buffer, &mr);
        VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(gpu, &mp);
        const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        uint32_t t = 0; while (t < mp.memoryTypeCount && !((mr.memoryTypeBits >> t & 1) && (mp.memoryTypes[t].propertyFlags & want) == want)) t++;
        VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO}; fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.pNext = &fl, ai.allocationSize = mr.size, ai.memoryTypeIndex = t;
        must(vkAllocateMemory(device, &ai, nullptr, &b.memory), "vkAllocateMemory");
        must(vkBindBufferMemory(device, b.buffer, b.memory, 0), "vkBindBufferMemory"), must(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.data), "vkMapMemory");
        VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO}; da.buffer = b.buffer; b.address = vkGetBufferDeviceAddress(device, &da);
        std::memset(b.data, 0, size);
        return b;
    }
    void run(const std::vector<uint32_t>& spirv, const std::vector<Buffer>& bound, const void* push, uint32_t push_bytes, uint32_t groups) {
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; mi.codeSize = spirv.size() * 4, mi.pCode = spirv.data();
        VkShaderModule module; must(vkCreateShaderModule(device, &mi, nullptr, &module), "vkCreateShaderModule");
        std::vector<VkDescriptorSetLayoutBinding> lb(bound.size());
        for (uint32_t i = 0; i < bound.size(); i++) lb[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; li.bindingCount = (uint32_t)lb.size(), li.pBindings = lb.data();
        VkDescriptorSetLayout sl; must(vkCreateDescriptorSetLayout(device, &li, nullptr, &sl), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, push_bytes};
        VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pi.setLayoutCount = 1, pi.pSetLayouts = &sl, pi.pushConstantRangeCount = push_bytes ? 1 : 0, pi.pPushConstantRanges = &pr;
        VkPipelineLayout pl; must(vkCreatePipelineLayout(device, &pi, nullptr, &pl), "vkCreatePipelineLayout");
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; ci.layout = pl;
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
        VkPipeline pipe; must(vkCreateComputePipelines(device, nullptr, 1, &ci, nullptr, &pipe), "vkCreateComputePipelines");
        const VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, (uint32_t)bound.size() + 1};
        VkDescriptorPoolCreateInfo di{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; di.maxSets = 1, di.poolSizeCount = 1, di.pPoolSizes = &ps;
        VkDescriptorPool dp; must(vkCreateDescriptorPool(device, &di, nullptr, &dp), "vkCreateDescriptorPool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; da.descriptorPool = dp, da.descriptorSetCount = 1, da.pSetLayouts = &sl;
        VkDescriptorSet set; must(vkAllocateDescriptorSets(device, &da, &set), "vkAllocateDescriptorSets");
        for (uint32_t i = 0; i < bound.size(); i++) {
            const VkDescriptorBufferInfo bi{bound[i].buffer, 0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; w.dstSet = set, w.dstBinding = i, w.descriptorCount = 1, w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, w.pBufferInfo = &bi;
            vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
        }
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ca.commandPool = pool, ca.commandBufferCount = 1;
        VkCommandBuffer cb; must(vkAllocateCommandBuffers(device, &ca, &cb), "vkAllocateCommandBuffers");
        VkCommandBufferBeginInfo be{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; vkBeginCommandBuffer(cb, &be);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe), vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, nullptr);
        if (push_bytes) vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, push_bytes, push);
        vkCmdDispatch(cb, groups, 1, 1);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
        vkEndCommandBuffer(cb);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1, si.pCommandBuffers = &cb;
        must(vkQueueSubmit(queue, 1, &si, nullptr), "vkQueueSubmit"), must(vkQueueWaitIdle(queue), "vkQueueWaitIdle");
        vkDestroyPipeline(device, pipe, nullptr), vkDestroyPipelineLayout(device, pl, nullptr), vkDestroyDescriptorPool(device, dp, nullptr), vkDestroyDescriptorSetLayout(device, sl, nullptr);
        vkDestroyShaderModule(device, module, nullptr), vkFreeCommandBuffers(device, pool, 1, &cb);
    }
    static std::vector<uint32_t> load(const char* path) {
        std::vector<uint32_t> w;
        if (FILE* f = std::fopen(path, "rb")) { uint32_t x; while (std::fread(&x, 4, 1, f) == 1) w.push_back(x); std::fclose(f); }
        if (w.empty() || w[0] != 0x07230203) { std::printf("%s: not SPIR-V\n", path); std::exit(2); }
        return w;
    }
};
