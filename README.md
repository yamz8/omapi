# Omapi

Send an HTTP request and read the response. Pick a method and a URL, add headers, a body, or a token, and send it from the keyboard.

![Omapi showing a request and its JSON response](screenshot.png)

Write `{{name}}` in the URL, a header, or the body and set the value under Variables. Those variables are shared by every saved request. An environment above the editor overrides them on the next send and is saved with the requests; None uses only the shared variables. Requests are kept in `~/.local/share/omapi/collection.json` on this machine, including tokens, in plain text.

## Shortcuts

| Key | Action |
| --- | --- |
| Ctrl+Enter | Send, or cancel the one in flight |
| Ctrl+N | New request |
| Ctrl+D | Duplicate the request |
| Ctrl+Shift+Backspace | Delete this request |
| Ctrl+S | Save requests |
| Ctrl+Up / Ctrl+Down | Previous or next request |
| Ctrl+1 … 6 | Params, headers, body, auth, variables, or checks |
| Ctrl+Shift+Enter | Run every saved request and its checks |
| Ctrl+M | Start or stop the local mock server |
| Ctrl+Shift+I | Import a cURL command |
| Ctrl+Shift+E | Copy the request as cURL, Python, or JavaScript |
| Ctrl+Shift+G | Focus the environment list |
| Ctrl+Shift+C | Copy the response |
| Ctrl+Z | Undo typing |
| Ctrl+Shift+Z | Redo typing |
| F1, Ctrl+? | Show or hide the shortcuts |
| Ctrl+Q, Ctrl+W | Quit |
