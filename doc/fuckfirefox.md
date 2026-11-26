# Fuckfirefox.

Fuckfirefox is a generic SPA app based on WebKitGTK and sets

```
webkit_settings_set_allow_file_access_from_file_urls(settings, TRUE);
webkit_settings_set_allow_universal_access_from_file_urls(settings, TRUE);
```

`fuckfirefox index.html` works and does not require a local webserver to run, and can access local .json files with normal JavaScript APIs like `fetch()`

## File saving from JavaScript

JavaScript can save files using the `saveFile(path, data)` function:

```javascript
// Save JSON
saveFile('data.json', JSON.stringify(myObject));

// Save text
saveFile('output.txt', 'Hello world');
```

By default, files can only be saved inside the basedir (or current working directory if no `--basedir` is set).

### Options

| Flag | Description |
|------|-------------|
| `--no-save` | Disable file saving entirely |
| `--save-at DIR` | Allow saving files only in DIR (overrides the basedir restriction) |

### Permission logic

1. `--no-save` disallows all saves.
2. `--save-at` restricts saves to the given directory (and subdirectories).
3. Otherwise, saves are restricted to the basedir (or CWD if no basedir).

### Implementation

The `saveFile()` function is injected into every page after load. It encodes the data as base64 and sends a synchronous `XMLHttpRequest` to `ffsave://<path>?<base64data>`. The native `ffsave://` scheme handler validates the path and writes the file.

See `demo/save-test.html` for an interactive test page.
