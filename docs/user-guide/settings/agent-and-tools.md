# Agent and tools settings

The Agent & tools section sets up the sidebar agent and the MCP endpoint, holds your agent commands, and lists your research reports.

## Commands

The commands you run by typing `/` in the agent panel. **New command** adds one, **Edit** changes its
name or text, and **Delete** removes it. See [Commands](../agent/agent-panel.md#commands).

{% hint style="warning" %}
**The agent does not work on Windows yet.** The sidebar agent and the MCP endpoint need macOS or Linux.
{% endhint %}

## Agent in the sidebar

Choose which agent the [agent panel](../agent/agent-panel.md) runs. Each one shows **Installed** or
**Not found**, the command Island starts and, if it is missing, how to install it. **Docs** opens
the agent's own documentation. The list and what each agent needs are in
[Choose an agent](../agent/agent-panel.md#choose-an-agent).

To use another agent, choose the custom option, type a command that starts an Agent Client Protocol
agent over stdio, and choose **Save**. If Island was started with `ISLAND_AGENT_COMMAND`, that
command runs instead, and the card says so.

**Open agent** opens the panel.

## MCP endpoint

The card shows whether the endpoint is running, the config to paste into another MCP client with a
**Copy config** button, and the path of the stdio bridge. See
[The MCP endpoint](../agent/mcp-endpoint.md).

## Trusted sites

**Settings > Agent & tools > Trusted sites** lists the sites you trust the agent on. For a trusted site, the agent acts without asking on the consequential actions described in [The agent panel](../agent/agent-panel.md#confirmations): submit buttons, words such as Buy or Delete, Enter in a form, scripts, navigation to another site in your tab, and closing your tab.

* To trust a site, choose **Trust this site** on a confirmation card. The site is added here.
* To stop trusting a site, click **Remove** beside it. The change takes effect at once.
* A trusted site covers its subdomains. Trusting `example.com` also trusts `shop.example.com`, but not `example.com.evil.net`.
* The list stores bare host names, without `www.`. Entries that are the same site are listed once.

Trust never covers card fields or an action the agent cannot classify. Those always ask. Password and sign-in code fields are always refused.

When the list is empty, the section says "No trusted sites yet. Choose “Trust this site” when the agent asks."

## Reports

This lists the finished answers from [Research](../agent/research-and-plan.md) and the tables from
[Collect from tabs](../agent/collect-from-tabs.md). Open a report to read it, copy it, save it or
continue it with the agent. **Delete** removes it from the list. The command palette finds reports
too.
