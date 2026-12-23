# Ad and tracker blocking

Island blocks requests for ads and trackers before they load. It uses Brave's `adblock` engine with two public filter lists: EasyList for ads and EasyPrivacy for trackers. Both are on by default.

## See what was blocked

* In the Native look, a shield at the left of the address field shows how many requests were blocked on the current page. It is hidden when there are none. Click it to open the blocking settings.
* In **All tabs**, a tab with blocked requests shows the count, such as "12 blocked".

The count starts again when the tab loads another page.

## Turn blocking off

1. Open **Settings > Privacy & blocking**.
2. Turn off **Block ads**, **Block trackers** or both.
3. Reload the page.

The setting applies to all your spaces.

## Allow a site

A page can break when something it needs is on a list. Allow the site to see if blocking is the cause.

1. Open **Settings > Privacy & blocking**.
2. Under **Allowed sites**, type the site, such as `example.com`, and click **Add**.
3. Reload the page.

Ads and trackers are then allowed on pages of that site and its subdomains. Type the name without `www.`, because `www.example.com` does not cover `example.com`. To block on the site again, click **Remove** beside it.

## What is not blocked

* Pages in Peek. Ads and trackers are not blocked there. Open the page as a tab to block on it.
* The page you open yourself. Blocking applies to what a page asks for.
* The space an ad leaves behind. Island blocks requests and does not hide parts of a page.

## Filter list updates

Island downloads the lists from `easylist.to` and keeps a copy on your computer. At launch it downloads them again if the copy is missing or more than four days old. To download them at once, click **Update now** in the settings.

Without a connection, Island uses the saved copy. If you have no saved copy yet, nothing is blocked until the first download succeeds.

## Related

* [Privacy and blocking settings](../settings/privacy.md)
