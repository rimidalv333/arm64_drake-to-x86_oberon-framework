# AGENTS.md of a port (copy into the port's own repository and fill in)

You work on a native base PS5 port of an ARM64 title. General knowledge: the framework at `<path or link>` (its `AGENTS.md` first). This file holds what is special here.

## Never
- Touch these files (translator stamp: everything would be translated again): `<list>`.
- Put lifted code, shader code or data of the title into source control: they are made by the build (`work/`, `dist/`).
- Delete. Move to `_to_delete/`.
- Raise these limits: textures <n> texels, `.bss` 176 MB, reserve 768 MB.
- Edit while the owner is building.

## Where to look
| For | Read |
|---|---|
| state of things | the newest `HANDOVER-*.md` |
| why something is as it is | the development log, the tag in the code |
| build, install, log | the how-to page |

## Checks before you say "done"
`<compile check>`, `<trial link>`, `<tests>`, `<stamp check>`

## The owner
How they want to be answered, what they can test and how often, what they decided and do not want to discuss again.
