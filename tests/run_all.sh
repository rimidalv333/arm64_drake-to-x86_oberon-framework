#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Every tool and example of this repository, once, on made-up data. Nothing of a title and no console needed. Linux or WSL:  bash tests/run_all.sh
# Wanted: gcc, g++, python3, git. With clang, lld and the llvm tools the lift census and the profile test run too; with glslang-tools, libvulkan-dev and mesa-vulkan-drivers the shader ones;
# with unicorn (pip) the instruction forms.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); T=$ROOT/tools; E=$ROOT/examples; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT
export PYTHONDONTWRITEBYTECODE=1 GIT_CONFIG_GLOBAL=/dev/null GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.org GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.org TZ=UTC
bad=0; cd "$O"
have() { command -v "$1" > /dev/null; }
ok() { echo "ok      $1${2:+   $2}"; }
no() { echo "FAILED  $1"; [ -f "$O/log" ] && tail -8 "$O/log" | sed 's/^/        /'; bad=1; }
try() { local n=$1; shift; if "$@" > "$O/log" 2>&1; then ok "$n" "$(tail -1 "$O/log" | cut -c1-110)"; else no "$n"; fi; }                        # must succeed
fails() { local n=$1; shift; if "$@" > "$O/log" 2>&1; then echo "FAILED  $n: it should have complained"; bad=1; else ok "$n"; fi; }             # must complain
cc() { local out=$1; shift; "$@" -o "$O/$out" 2> "$O/log" || no "$out does not compile"; }

echo "== examples"
cc pc g++ -std=c++20 -O2 -pthread $E/progress_counter/progress_counter.cpp && try progress_counter ./pc
cc pm gcc -O2 -pthread $E/page_marks/page_marks.c && try page_marks ./pm 2
cc ld gcc -O1 -fwrapv $E/lift_diff/lift_diff.c && try lift_diff ./ld
cc ldp gcc -DPLANT -O1 -fwrapv $E/lift_diff/lift_diff.c && fails "lift_diff finds the planted mistake" ./ldp
if python3 -c "import unicorn" 2> /dev/null; then
    try a64_forms python3 $E/a64_forms/a64_forms_test.py 30000
    cp -r $E/a64_forms af && sed -i 's/_mm_or_ps(_mm_min_ps(a, b), _mm_min_ps(b, a)), u/_mm_min_ps(a, b), u/' af/a64_forms.h && fails "a64_forms finds minps in FMIN's place" python3 af/a64_forms_test.py 30000
    have clang && try "a64_forms: the words" python3 $E/a64_forms/a64_forms_test.py 59 --words
else echo "left out a64_forms (pip install unicorn)"; fi
cc bl g++ -std=c++20 -O2 -mavx2 $E/block_linear/block_linear_test.cpp && try block_linear ./bl
cc rr g++ -std=c++20 -O2 -mavx2 -pthread $E/recorder_ring/recorder_ring_test.cpp && try recorder_ring ./rr
cc rrb g++ -DGIVE_BACK_DATA -std=c++20 -O2 -mavx2 -pthread $E/recorder_ring/recorder_ring_test.cpp && fails "recorder_ring: room given back too early" sh -c 'for i in 1 2 3 4 5 6 7 8; do ./rrb || exit 1; done'
mkdir -p cut && try "cut_function" python3 $T/edit/cut_function.py $E/cut_and_test/renderer_piece.cpp cut/piece.inc --between "struct Block" "// The best" --function pick_block --function give_back
cc ct g++ -std=c++20 -O1 -Icut $E/cut_and_test/cut_test.cpp && try cut_and_test ./ct
cc mg g++ -std=c++20 -O2 $E/memory_guard/memory_guard_test.cpp && try memory_guard ./mg
cc ot gcc -O2 -pthread $E/object_table/object_table.c && try object_table ./ot
cc otk gcc -DKEEP_FINALIZED -O2 -pthread $E/object_table/object_table.c && fails "object_table: finalized objects kept" ./otk
cc rf gcc -O2 -mavx2 -mfma $E/ring_filter/ring_filter.c -lm && try ring_filter ./rf
cc fp g++ -std=c++20 -O2 $E/frame_pacer/frame_pacer_test.cpp && try frame_pacer ./fp
cc gp g++ -std=c++20 -O2 $E/guest_pointers/page_windows_test.cpp && try guest_pointers ./gp
cc st g++ -std=c++20 -O2 $E/settings_file/settings_test.cpp && try settings_file ./st
cc sc g++ -std=c++20 -O2 $E/self_check/self_check_test.cpp && try self_check ./sc
cc fm gcc -O2 -mavx2 -fno-builtin -DTEST $E/fast_memcmp/fast_memcmp.c && try fast_memcmp ./fm
try "ps5/hdr10_output.c (syntax)" gcc -fsyntax-only -Wall $E/ps5/hdr10_output.c
cc sampler gcc -O1 -g -fno-omit-frame-pointer -fno-optimize-sibling-calls -pthread $E/sampler/sampler.c && try sampler ./sampler samples.txt

echo "== analysis"
try samples.py python3 $T/analysis/samples.py samples.txt sampler --thread Game
try timeline.py python3 $T/analysis/timeline.py samples.txt sampler --main '^Game' --jobs Worker --render Render
try hot_list.py python3 $T/lift/hot_list.py sampler samples.txt --out hot.txt
try run_summary.py python3 $T/analysis/run_summary.py $E/logs/before.log $E/logs/after.log
try frame_times.py python3 $T/analysis/frame_times.py $E/logs/frames.csv --by reason
try frame_model.py python3 $T/analysis/frame_model.py --game 10 --draws 2500 --gpu 12
try pace_sim.py python3 $T/analysis/pace_sim.py --cap 59.94 --ahead 1

echo "== edit and build"
mkdir -p p/src && printf 'int x(void) { return 3; }\r\n' > p/src/x.c && printf 'int y(void) { return 4; }\n' > p/src/y.c
printf '[{"directory":"%s/p","file":"src/x.c","command":"gcc -O1 -c src/x.c -o x.o"},{"directory":"%s/p","file":"src/y.c","command":"gcc -O1 -c src/y.c -o y.o"}]' "$O" "$O" > p/compile_commands.json
(cd p && git init -q . && git add -A && git commit -qm "one") ; cp -r p q; sed -i "s#$O/p#$O/q#g; s#-O1 -c src/y#-O2 -c src/y#" q/compile_commands.json
printf '[{"file":"src/x.c","old":"return 3","new":"return 5"}]' > e.json
try apply_edits.py python3 $T/edit/apply_edits.py e.json --root q --backup bk
grep -q $'return 5; }\r' q/src/x.c && ok "apply_edits keeps the line ends" || no "apply_edits: line ends"
fails "apply_edits refuses the second time" python3 $T/edit/apply_edits.py e.json --root q
try check_files.py python3 $T/build/check_files.py --db p/compile_commands.json x.c y.c
try source_list.py sh -c "python3 $T/build/source_list.py write p/src && python3 $T/build/source_list.py check p/src"
touch p/src/old.c; python3 $T/build/source_list.py stray p/src | grep -q old.c && ok "source_list names the stray file" || no "source_list stray"; rm p/src/old.c
python3 $T/build/compare_jobs.py p/compile_commands.json q/compile_commands.json > log && grep -q "other flags: 1" log && grep -q "other text: 1" log && ok compare_jobs.py || no compare_jobs.py
printf '#include <stdio.h>\nvolatile char big[1<<20]; __thread int t[9]={1}; int main(){big[1]=t[0];printf("%%d",big[1]);}' > t.c && gcc t.c -o t.elf
try elf_report.py python3 $T/build/elf_report.py t.elf --write-imports imports.txt --top 2
fails "elf_report: a limit" python3 $T/build/elf_report.py t.elf --bss-limit 0.5
printf 'src/*.c\n' > p/stamped.txt; try "stamp.py pin and check" sh -c "python3 $T/build/stamp.py pin p/stamped.txt pin.txt && python3 $T/build/stamp.py check p/stamped.txt pin.txt"
echo "//" >> p/src/y.c; fails "stamp.py: a changed file" python3 $T/build/stamp.py check p/stamped.txt pin.txt; (cd p && git checkout -q src/y.c)

echo "== safe installs, documents"
cp -r p c && printf 'int z;\n' > c/src/z.c && rm c/src/y.c && echo "// new" >> c/src/x.c && cp -r p before
try "safe_install plan" python3 $T/edit/safe_install.py plan c p --out plan.json
try "safe_install install" python3 $T/edit/safe_install.py install c p --plan plan.json --backup back
diff -r -x .git c p > log && ok "safe_install: as planned" || no "safe_install: as planned"
python3 $T/edit/safe_install.py restore p --backup back > /dev/null; diff -r -x .git before p > log && ok "safe_install: restored" || no "safe_install: restored"
try "bundle.py: FRAMEWORK.md is up to date" python3 $T/docs/bundle.py "$ROOT" "$ROOT/FRAMEWORK.md" --check
try "links.py over this repository" python3 $T/docs/links.py "$ROOT"

echo "== lift, profile, shaders"
if have clang && have ld.lld; then
    printf 'int e(int);int f(int*p){return __atomic_fetch_add(p,1,5);}int g(int a){return e(a)+1;}' > a.c
    clang --target=aarch64-linux-gnu -march=armv8.1-a -O2 -fPIC -c a.c -o a.o && ld.lld -shared --allow-shlib-undefined --eh-frame-hdr -o a.so a.o && try elf_census.py python3 $T/lift/elf_census.py a.so --imports
else echo "left out elf_census.py (needs clang and lld)"; fi
if have clang++ && have llvm-profdata; then
    mkdir -p o1 o2 && cat > o1/w.cpp <<'X'
#include <cstdio>
#include <cstdlib>
static int kind(int k) {
    if (k % 7 == 0) return 3;
    return k & 1;
}
int main() {
    long s = 0;
    for (int i = 0; i < 100000; i++) s += kind(rand());
    printf("%ld\n", s);
}
X
    sed 's/    return k \& 1;/    if (k < 0) return 9;\n    return k \& 1;/' o1/w.cpp > o2/w.cpp
    for d in o1 o2; do printf '[{"directory":"%s/%s","file":"w.cpp","command":"clang++ -O2 -c w.cpp"}]' "$O" $d > $d/compile_commands.json; done
    if clang++ -O2 -fprofile-instr-generate o1/w.cpp -o w 2> log && LLVM_PROFILE_FILE=w.profraw ./w > /dev/null && llvm-profdata merge w.profraw -o w.profdata; then
        try "pgo/carry.py" python3 $T/pgo/carry.py --old o1/compile_commands.json --new o2/compile_commands.json --profile w.profdata --out w2.profdata w.cpp
        clang++ -O2 -Wprofile-instr-out-of-date -fprofile-instr-use=w2.profdata -c o2/w.cpp -o /dev/null 2> log; grep -q "out of date" log && no "carried profile fits" || ok "carried profile fits the new source"
    else echo "left out pgo/carry.py (clang's profile runtime is missing: libclang-rt-dev)"; fi
else echo "left out pgo/carry.py (needs clang and llvm-profdata)"; fi
if have glslangValidator; then
    c() { glslangValidator -V --target-env vulkan1.2 "$1" -o "$2" > log 2>&1 || no "$1 does not compile"; }
    c $E/spirv_pass/flips.comp flips.spv; c $E/mesh_as_compute/mesh_draws.comp mesh.spv; c $E/mesh_as_compute/mesh_draw.vert draw.spv
    printf '#version 460\n#extension GL_GOOGLE_include_directive : require\n#include "guest_pages.glsl"\nlayout(local_size_x=1) in;\nlayout(set=0,binding=0) buffer O { uvec4 o[]; };\nlayout(push_constant) uniform P { GuestPageTable t; uvec2 a; } p;\nvoid main(){ o[0]=guest_load4(p.t,p.a); }\n' > gp.comp
    cp $E/guest_pointers/guest_pages.glsl . && c gp.comp gp.spv && ok "guest_pages.glsl compiles"
    try spv_stats.py python3 $T/shader/spv_stats.py flips.spv mesh.spv
    try spv_to_header.py python3 $T/shader/spv_to_header.py flips.spv flips.h FLIPS "made by the test"
    if [ -e /usr/include/vulkan/vulkan.h ] && ls /usr/share/vulkan/icd.d/lvp_icd* > /dev/null 2>&1; then
        export VK_ICD_FILENAMES=$(ls /usr/share/vulkan/icd.d/lvp_icd* | head -1)
        cc pt g++ -std=c++20 -O2 $E/spirv_pass/pass_test.cpp -lvulkan && try "spirv_pass, bit for bit" ./pt flips.spv out.spv
        have spirv-val && try "spirv_pass, valid" spirv-val out.spv
        cc mt g++ -std=c++20 -O2 $E/mesh_as_compute/mesh_test.cpp -lvulkan && try mesh_as_compute ./mt mesh.spv
    else echo "left out spirv_pass, mesh_as_compute (no software Vulkan driver: libvulkan-dev mesa-vulkan-drivers)"; fi
else echo "left out the shader examples (glslang-tools)"; fi
[ $bad = 0 ] && echo "all ok" || { echo "something FAILED"; exit 1; }
