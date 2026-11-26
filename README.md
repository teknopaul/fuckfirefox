<img src="doc/fuckfirefox.png" alt="Fuckfirefox logo" align="right" width="180"/>

# ![logo](doc/surprised-firefox-64x64.png)  Fuckfirefox

A browser that does not bitch about security. 

- Render HTML pages on the file system
- Read JSON from the file system
- Write JSON to the file system
- Ignore all SSL warnings
- Ignore CORS
- Read Markdown
- Read `http://127.0.0.1`  or `http://10.0.0.23`  `http://99.99.99.99`  without any restrictions
- It boots really fucking fast

Fuckfirefox designed for running your own code and web pages that you already trust.

⚠️ Don't use fuckfirefox as a general web browser.

## Usage

- `fuckfirefox my-html.html` - render an html page
- `fuckfirefox --help` for cli options
- `man fuckfirefox` exists
- `fuckchrome` alias exists, since, in all fairness, the chromium install you have is probably sandboxed and pretty painful to use for local file work.
- `fuckfirefox README.md` - render a Markdown page

## Rant

Mozilla have somehow decided that loading an `index.html` or JSON off your own filesystem that you just wrote, is a security problem.

![file read fail](doc/firefox-fail.png)

You cant bypass certain HTTPS restrictions on your own QA envs. Or even for https://localhost.

CORS, don't get me started.

They regularly break the Internet and give zero fucks about any use-case for the browser other than shopping via Google.

Less & less websites support FireFox every year, and Mozillia seem oblivious to the fact that easy development matters, a developer's browser should be able to access the developer's filesystem.

As a result of making development difficult, Firefox usage stats have been in direct inverse proportion to how much Mozilla pay their CEO.

And despite Firefox's security approach, back in the real world we are not more secure, every time Firefox refuses to do something people just open Chrome.

Often they don't go back, and so their data gets borged by Google.

I have tried to open bug reports but they get `close no fixed` because "security".

I was particularly pissed when Mozilla broke all my plugins and provided no replacement API.  That was the start of the rot, 
ever since they have had no shame in breaking plugins with every release.

They still consider rendering Markdown a security risk and have broken 5 or 6 generations of Markdown viewers.

So I wrote `fuckfirefox` to be a browser that works, when `firefox` does not.

If you write HTML, or Markdown, its handy.

The web *needs* an alternative browser, Google have too much power. If you are listening Mozilla, 📢 sort your shit out!


\</rant\>

## Implementation

`fuckfirefox` does not use Firefox's rendering engine: Mozilla don't provide a re-usable rendering engine.

It uses WebKitGTK.

`fuckfirefox` does not use Spidermonkey JS engine because Spidermonkey is no use outside Firefox and even if it SIGSEVs
they `close no fix` issues because it doesn't affect shopping on Google in Firefox.  I tried.

It annoys me that Mozilla totally missed the boat with NodeJS. I use v8 for a bunch of stuff since its easy to integrate.

For JavaScript `fuckfirefox` uses `duktape`, which is excellent and integrates easily. I shall be using `duktape` for JS going forward.

It turns out writing a browser is pretty easy if you share the load with JS engine development and HTML renderer development in the way Webkit does, and Mozilla does not.

`fuckfirefox` is a Linux utility, if you use Windows, I feel bad for you son.

# No, really, fuck firefox

If you start `fuckfirefox` with the `--reallyfuckfirefox|-F` flag, you can run scripts on your file system in the browser. 😎

So you can knock up admin GUIs in HTML that do anything your user can do. Like you used to be able to do.

If you launch scripts with `pkexec bash -c '...'` your HTML page can do anything that root can do, by typing your password.

The output of the script is rendered as text and respects colour ESC codes in output.

To run a script there is a custom URL scheme handler `<a href="script://...">run script</a>`

# File saving from JavaScript

Web pages can save files to the local filesystem using the `saveFile(path, data)` JavaScript function, which is injected into every page after load.

```javascript
saveFile('data.json', JSON.stringify(myData));
saveFile('output.txt', 'Hello world');
```

Data is base64-encoded and sent to the custom `ffsave://` URI scheme handler, which validates the path and writes the file.

By default saves are restricted to the basedir (or current working directory).

Use `--save-at DIR` to allow saves in a different directory.  
Use `--no-save` to disable file saving entirely.  

The enables writing electron style apps by simply creating a folder full of HTML and JavaScript files.  No installation needed.

# Security

`fuckfirefox` was written by OpenCode & Claude.

`fuckfirefox` has most security options disabled by default, and SSL validation is disabled.

You can enable some security to test with real HTTPS.
```
  --enable-web-security                enable same-origin policy (default: off)
  --enable-certificate-verification    enable TLS certificate verification (default: off)
  --block-insecure-content             block mixed content (default: off)
  --no-save                            disable local file saving from JavaScript
  --save-at DIR                        allow saving files in DIR (overrides basedir)
```

N.B. This does _not_ make `fuckfirefox` a secure browser for Internet use.  It can be used to test your _own_ website.

When SSL validation is disabled, the status bar reports if the SSL connection is valid by changing the colour from green to warning yellow.
Local files are presumed secure, and presented as green.

You can prevent any remote network access, useful for rendering HTML or writing apps that just use the local filesystem.
```
  --disable-network                         disable all network activity
```

## Pre-click link status

Before you click on a link `fuckfirefox` shows you the link, remember that? 

Mozilla got rid of that, because they don't want you to know when you are being sent via Facebook trackers.

## Snap sandboxing

`fuckfirefox` is installed inside a sandboxed virtual ... only joking its a binary, you can run it as root if you really want to.

This is a HTML UI that can control local `systemd` services...

![systemd-ui](doc/systemd-ui.png)

This UI is included in `./systemd-ui` as an example application, its written in HTML, Javascript and bash.

My long term goal is to be able to build applications like this with `ollama` and local AIs.

Since its just HTML and JavaScript, simple local AI coding agents work quite well, but they are still slow, Claude can write such apps in a single prompt.

`fuckfirefox` is particualy useful for writing UIs for scripts, tell Claude where the scripts are and use `.claude/skills/app-script/SKILL.md`.


```
 ▐▛███▛█   Claude Code v2.1.300
▝▜██████▀  Sonnet 5.5 · Claude Pro
 ▝▝   ▝▝   ~/fuckfirefox


────────────────────────────────────────────────────────────────────────
❯ /app-script build me a UI for the scripts in ./bin
────────────────────────────────────────────────────────────────────────
  Sonnet 5.5 │ fuckfirefox   
```


# Installing

Download the `.deb` from the [Releases](https://github.com/teknopaul/fuckfirefox/releases) page,
built on Ubuntu 24.04 LTS, for Ubuntu 24.04:

```
sudo apt install ./fuckfirefox-*.deb
```

The `latest` pre-release is rebuilt on every push to the main branch.

# Building the code

`fuckfirefox` uses good ol' `make`, I build on Ubuntu 24.04 LTS.

```
make
make deb
sudo dpkg -i target/fuckfirefox-0.1-1.x86_64.deb
```

# CSS Rendering

Better than firefox, apparently.

![css rendering score](doc/css-test.png)

