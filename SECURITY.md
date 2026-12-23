# Security policy

This is an early-stage public game project. Use GitHub's private vulnerability reporting feature, when enabled, to notify the repository owner. Otherwise contact the owner privately. Do not disclose vulnerabilities, actual tokens, credentials, or private user data in public issues or social media.

- Keep credentials out of source, Unreal configuration defaults, assets, logs, screenshots, and build artifacts.
- Use least-privilege access, unique credentials, multifactor authentication, and the system credential manager.
- Review dependencies and plugins before adding them.
- If a credential is exposed: revoke or rotate it immediately, notify the owner privately, assess affected access, and clean up affected history when appropriate. Deleting the current file is not enough.
- Keep repository workflows read-only unless a narrowly scoped write permission is necessary.
- Never enable a paid security product or grant an integration access without the owner's approval.

Automated scanning supplements, but does not replace, review and credential hygiene. It cannot inspect all large binary assets or every possible secret.
