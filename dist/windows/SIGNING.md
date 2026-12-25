# Code signing of the Windows installer

The installer is signed with [SignPath Foundation](https://signpath.org/) (free for open source projects).
The private key stays in their HSM.
The workflow `.github/workflows/strawberrytag-windows.yaml` builds the installer, SignPath signs it in the job `sign`, then the checksum is made again and both are attached to the release.

Until the SignPath variables below exist, the job `sign` is skipped and the installer is released unsigned.
When they exist, a failed signing stops the release, no unsigned installer is attached.

## Setup

1. Apply at https://signpath.org/apply for the project (GPLv3, public repository `FrHolle/Quavel`).
   SignPath checks the project before it accepts it.
2. Install the SignPath GitHub App on the repository and create the project in SignPath with the artifact configuration for the single file `*-setup.exe` (Authenticode, the artifact is the ZIP SignPath gets from the workflow artifact `quavel-installer-unsigned`).
   Set the origin verification to this repository, so only builds of this workflow can be signed.
3. In the repository settings add:
   - Secret `SIGNPATH_API_TOKEN`: API token of a SignPath user that may submit to the signing policy.
   - Variable `SIGNPATH_ORGANIZATION_ID`
   - Variable `SIGNPATH_PROJECT_SLUG`
   - Variable `SIGNPATH_SIGNING_POLICY_SLUG` (usually `release-signing`)
4. Publish a release or run the workflow by hand and check the installer: right click, Properties, Digital Signatures.

The publisher shown by Windows is "SignPath Foundation".
Only the installer is signed, the portable ZIP and the DLLs and `strawberry.exe` inside are not.
