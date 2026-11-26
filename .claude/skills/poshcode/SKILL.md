---
name: poshcode
description: ensure new C and bash code is written in the project style in the first place, avoiding the need to professionalize later
allowed-tools: bash
---

Write code that is already clean — so `bin/professionalize.sh` has nothing to fix.

This skill summarises the style rules to apply **while writing** C and bash code, not after.

## C style

Follow `doc/c-coding-standards.md`

### Comments

- Use `/* ... */` block comments only — never `/** ... **/`, `/***`, or `****/`.
- No `===`, `---`, `───`, or any repeated decorative characters inside comments.
- No blank line immediately after `*/`.
- One space after the leading `*` on each comment line — never two.
- No trailing whitespace on any line.

```c
/* good */
/*
 * Also good — multi-line block comment.
 * Second line.
 */

/***  BAD — extra stars                ***/
/* ============================  BAD   */
/* ---  BAD  ---                       */
```
