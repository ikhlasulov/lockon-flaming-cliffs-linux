# Security

This project contains shell and Python scripts. It does not collect
telemetry, require an account or contact a server during gameplay.

## Network access

`install.sh` downloads Wine, DXVK and winetricks from their official release
URLs. The versions are pinned and their SHA-256 checksums are verified before
use. The downloaded programs run with the user's privileges; review the
pinned upstream projects if you need to audit them.

`run.sh` does not access the network. `winetricks` is run only during
installation to add Microsoft runtime components to the local Wine prefix.

## Reporting a vulnerability

Please do not open a public issue for security-sensitive reports. Contact the
maintainer through the GitHub profile:

https://github.com/ikhlasulov

Include the affected script, the distribution and a minimal reproduction.
