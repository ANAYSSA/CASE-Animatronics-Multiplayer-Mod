---
name: case-release-verification
description: Verify CASE APK and IPA candidates, upgrade paths, device coverage and release provenance.
---

Run archive member checks against the correct user-supplied build 104 XAPK and build 13 IPA. Compare both Android ABIs, signature and alignment. On iOS verify Mach-O architectures, nested signatures and preserved Unity scene data. Keep the signing identity compatible when installing over the user's co-op copy. For a public IPA remove personal profiles and entitlement identities and verify the resulting archive separately.

Record SHA-256 of the exact build installed on each phone and the public counterpart if it was re-signed. Run independent review, then compare the device acceptance table against the release gate in AGENTS.md. If a test fails, name the scenario and retain the candidate for follow-up. After authorized publication compare each GitHub asset digest and anonymously check both download links.
