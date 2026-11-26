## Script execution

Script execution should report exit code when the script finishes.

When running scripts right click should have an option to "Stop" (equivalient of Ctrl+C) and "Kill" which should be kill -9

Right click popup menu should have a "🏡 home" option that goes back the html page initially loaded
Right click popup menu should have exit option

Options are backwards we should default to no security and allow enabling it with CLI flags

        "  --no-sandbox                         disable all sandboxing (default: on)\n"
        "  --disable-web-security               disable same-origin policy (default: on)\n"
        "  --ignore-certificate-errors          disable TLS verification (default: on)\n"
        "  --allow-running-insecure-content     allow mixed content (default: on)\n"

we need to be able to set --basedir,  so `./target/fuckfirefox -b . -F demo/script-test.html`   starts showing `demo/script-test.html`  but a link to `demo/test-ouitput.sh` is found.
Basedir should apply to script relative paths for HTML links too.

Right click should have an "About" options that shows a pupup dialog with clickable links to
- https://tp23.org
- https://teknopaul.org

We need a test page that includes a JavaScript link that shows a popup.

Add a feature to allow JavaScript to save `.json` or any other data in JavaScript, on the local file system.
There should be a command line option `--no-save` to disable this feature.
By default you should only be able to save files inside the basedir.
You should be able to override this check with `--save-at`   e.g. `--save-at $HOME/json` so you can save anywhere.
We need a test page.
Docs should be updated.

