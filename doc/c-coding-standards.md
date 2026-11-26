# C coding standards

Follow exisiting style in general.

Use kernel style `snake_case` in general.

Constants in `.h` header files.

Min line length 140 chars, avoid multi-line statements broken because of line length.
`printf()` should be on one line where possible, even if its over 140, so we can grep the logs easily.
Keep log messages concise.

Avoid "SBO" comments, avoid "stating the bleeding obvious".

`do`, `for` & `while` statements should use brackets `{}` always.
if statements can be single line if they fit on a single line and have a single statement
only use this approach for repetitive early exit from functions  `if (rc) return NGINX_OK;`
don't combine blocks onto a single line: avoid `if (thing) {xxx; yyy}`

Snip testing

`#includes` and `#defines` at the top of the `.c` files, includes first.

add `SNIP_xxx` markers only when a snip test does exist so that the markers show what coverage we have.
add `SNIP_xxx` markers after `#incldues` usually after `#defines` unless the defines are used in snip testing.
Try to keep new related code together in the file for easy grouping with `SNIP_xxx` markers.
When adding code between snip markers always run `make test-snip` to verify no changes broke existing tests.
