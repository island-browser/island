# The MCP endpoint

Island serves its browser tools to other programs over MCP, the Model Context Protocol. An MCP
client such as Claude Code, Claude Desktop or Cursor can then read and drive the browser you have
open. Island's own [agent panel](agent-panel.md) uses the same tools.

{% hint style="warning" %}
**The agent does not work on Windows yet.** The MCP endpoint does not start there either. It needs macOS or Linux.
{% endhint %}

## Connect a client

The endpoint starts with Island and listens on your computer only, at
`http://127.0.0.1:<port>/mcp`. The port is 9223, or another free one if 9223 is taken.

1. Open **Settings > Agent & tools > MCP endpoint**.
2. Choose **Copy config**.
3. Paste it into your client's MCP settings.

The config holds a token that changes every time Island starts, so copy it again after a restart.

Set the client's tool timeout to at least 150 seconds. Otherwise it may stop waiting while Island
asks you to confirm an action.

## Clients that only use stdio

Island ships a bridge program, `island_mcp_bridge`, next to the browser program. On macOS it is in
`Island.app/Contents/MacOS/`. The same Settings card shows its full path. Point your client at it
as a stdio MCP server. Island must be running.

The bridge finds Island by itself, through the discovery file, so you do not copy a token. After you
restart Island, it reads the file again, so you can leave your client running. With
`ISLAND_MCP_URL` and `ISLAND_MCP_TOKEN` there is nothing to read again: restart the bridge after you
restart Island. To point it elsewhere, set `ISLAND_MCP_URL` and `ISLAND_MCP_TOKEN`, or pass
`--endpoint-file <path>`.

## The discovery file

While Island runs, `agent-endpoint.json` holds the address and the token. Only your user account
can read it.

| System | Folder |
| --- | --- |
| macOS | `~/Library/Application Support/Island/` |
| Linux | `~/.local/share/Island/`, or `$XDG_DATA_HOME/Island/` if that variable is set |

## What a client can do

* List, open, navigate, activate, pin and close tabs, and work with spaces, split view and the
  sidebar.
* List bookmarks and favorites, and add or remove them.
* Read a page, take a screenshot, click, type, press keys, scroll and run scripts.

A client cannot read or act on the content of Island's Settings or research Plan tabs. They still
appear in the list of tabs, and a client can switch to them.

The same [confirmation cards](agent-panel.md#confirmations) apply as for the agent panel, and so do
your trusted sites. A card waits in the agent panel, which does not open by itself; the agent dot
turns orange. Read [what confirmations do not stop](agent-panel.md#what-confirmations-do-not-stop)
before you connect a client.

## Who can use it

Any program that has the token can use these tools, including reading pages where you are signed
in. A program running under your user account can read the discovery file and get the token.

To turn the endpoint off, start Island with `ISLAND_AGENT_ENDPOINT=off`. The agent panel's browser
tools use the same endpoint, so they stop working too. To use a different port, set
`ISLAND_AGENT_PORT`.
