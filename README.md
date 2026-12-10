# Omapi

Send an HTTP request and read the response. Pick a method and a URL, add headers, a body, or a token, and send it from the keyboard. Omapi follows the Omarchy theme and language, and runs on any Linux desktop with Qt 6.

![Omapi showing a request and its JSON response](screenshot.png)

## What it does

- **Requests in folders.** The list on the left is a tree. Click a folder to fold it; a new request or folder goes into the folder you last touched. Ctrl+Up and Ctrl+Down walk the requests that are showing.
- **Params, headers, body, auth, and checks.** The body is raw text, a form, multipart, or GraphQL, and JSON is colored as you type it. Auth is a bearer token, Basic, an API key in a header or the query, or an OAuth client-credentials token Omapi fetches for you.
- **Variables and environments.** Write `{{name}}` in the URL, a header, or the body and set the value under Variables. Those are shared by every request. Pick an environment at the top right, and its values override the shared ones on the next send.
- **Checks.** A request can check the status, a header, or a JSON path such as `users.0.name` after each send. Ctrl+Shift+Enter runs every saved request and reports which checks failed.
- **Import and export.** Ctrl+Shift+I takes a cURL command, such as one copied from a browser's network tab. Ctrl+Shift+E copies the open request as cURL, Python, or JavaScript, with variables filled in. Ctrl+Shift+O opens a Postman collection and adds it beside what is saved, in a folder of its own with its folders, bodies, and auth kept. Ctrl+Shift+P writes every folder and request back out as Postman, and Ctrl+Shift+K as Markdown. All three use the desktop's own file dialog.
- **History and a mock server.** Each send is appended to a history of the last 200, and Ctrl+Shift+H lists them, newest first. Ctrl+M serves every saved request's path on 127.0.0.1, answering with its body, to try a client against.

Drag the line between the request and the response to give either one more room. The three dots above the list open a menu of everything that is not a field, with its key beside it.

## Build

Omapi needs CMake, a C++17 compiler, and Qt 6 (base, declarative, and SVG).

```sh
bin/build                                  # build/omapi
bin/test                                   # the tests, offscreen
cmake --install build --prefix ~/.local    # the app launcher entry
```

## Where things are kept

Requests are saved to `~/.local/share/omapi/collection.json`, with `history.json` and `cookies.json` beside it. Tokens and passwords are in those files as plain text, so they are readable by you alone. `share/demo-collection.json` is a made-up collection that uses every part of the window; copy it over `collection.json` to look around. The names and tokens in it are examples.

A redirect to another host is followed without the Authorization header, the cookies, or the API key, and an API key sent in the query is left out of the history.

## Shortcuts

| Key | Action |
| --- | --- |
| Ctrl+Enter | Send, or cancel the one in flight |
| Ctrl+N | New request |
| Ctrl+Shift+N | New folder |
| Ctrl+D | Duplicate the request |
| Ctrl+Shift+Backspace | Delete this request |
| Ctrl+S | Save requests |
| Ctrl+Up / Ctrl+Down | Previous or next request |
| Ctrl+1 … 6 | Params, headers, body, auth, variables, or checks |
| Ctrl+Shift+Enter | Run every saved request and its checks |
| Ctrl+M | Start or stop the local mock server |
| Ctrl+Shift+I | Import a cURL command |
| Ctrl+Shift+O | Import a Postman collection |
| Ctrl+Shift+P | Export a Postman collection |
| Ctrl+Shift+K | Export a Markdown document |
| Ctrl+Shift+E | Copy the request as cURL, Python, or JavaScript |
| Ctrl+Shift+G | Focus the environment list |
| Ctrl+Shift+C | Copy the response |
| Ctrl+Shift+H | Show or hide history |
| Ctrl+Z | Undo typing |
| Ctrl+Shift+Z | Redo typing |
| F1, Ctrl+? | Show or hide the shortcuts |
| Ctrl+Q, Ctrl+W | Quit |
