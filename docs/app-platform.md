# AstraOS Application Platform and Astra Store (Draft)

## Static catalog first
The Store is a distribution and update service, not a boot dependency. The first version needs no custom always-on backend:
- App metadata is stored as version-controlled JSON.
- App binaries are published as GitHub Releases.
- The Store client fetches catalog metadata and packages only when online.
- Installed apps and local metadata remain available offline.
- Catalog and package files can later be mirrored to another static host.

GitHub is an initial distribution host, not a permanent architectural dependency.

## Future package format
A proposed `.apkg` package should include:
- package identifier and semantic version;
- supported CPU architectures;
- application entry point and runtime requirements;
- declared permissions;
- file manifest and cryptographic hashes;
- publisher identity and digital signature;
- minimum AstraOS API version.

Do not run package install scripts as root. Validate paths, hashes, signatures, permissions and compatibility before installing files.

## SDK and ABI
Before third-party apps are supported, AstraOS needs a documented user-space ABI, SDK and versioning policy. System apps should use the same public APIs as third-party apps.

## Trust model
A public Store needs package signatures, release provenance, a signing-key rotation/revocation policy and a vulnerability-reporting process. HTTPS alone is not sufficient package integrity protection.

## Future hosting
A database and application server are only needed later for optional features such as accounts, reviews, paid purchases or personalized recommendations. None are required for the first Store.
