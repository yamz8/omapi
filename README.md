# Omapi

Send an HTTP request and read the response. Pick a method and a URL, add headers, a body, or a token, and send it from the keyboard.

`share/demo-collection.json` is a made-up collection that uses every part of the window: folders, an environment, each body, each kind of auth, and checks. The names and tokens in it are examples.

![Omapi showing a request and its JSON response](screenshot.png)

Write `{{name}}` in the URL, a header, or the body and set the value under Variables. Those variables are shared by every saved request. An environment above the editor overrides them on the next send and is saved with the requests; None uses only the shared variables. Requests are kept in `~/.local/share/omapi/collection.json` on this machine, including tokens, in plain text.

Ctrl+Shift+O imports a Postman collection in place of the saved requests. A folder is kept in the name, as `Folder / Name`, and the collection's variables replace the shared ones. Ctrl+Shift+P writes the requests back out, and Ctrl+Shift+K writes them as Markdown. Each send is appended to `history.json` beside the collection. Ctrl+Shift+H lists them, newest first.

Requests can be grouped into folders. Ctrl+Shift+N asks for a folder name. The list shows the folder you have open, and a request with no folder stays at the top. Menu, in that list, opens import, export, history, the mock server, and the shortcut list. The same keys still work.

Drag the line between the request and the response to give either one more room. A short list stays short, so the response is not pushed to the bottom.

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
