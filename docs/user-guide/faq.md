# FAQ

**Partly written.** The extensions answer below is current; the other questions are still planned.

Short answers to common questions.

## Can I install extensions?

No. Island does not run browser extensions, including the Chrome Web Store's "Add to Chrome" button, because it uses the Alloy runtime.

## What this page will cover

* Is Island Chromium?
* Why is it unsigned?
* Does Island sync or have profiles?
* Where is my data kept, and does anything leave my computer?
* Which platforms are supported?
* How do I get updates?

## Where are my sign-ins stored?

Each space keeps its cookies and website data under Island's `Web Data` profile directory.
Files use private directory permissions. On macOS, Island uses Chromium's mock keychain.
On Linux it uses the basic password store. Keep the profile inside your OS account, since
these stores do not offer encryption tied to a login keychain.
