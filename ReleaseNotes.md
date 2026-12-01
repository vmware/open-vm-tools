#                      open-vm-tools 13.1.10 Release Notes

Updated on: 1 Dec 2026

open-vm-tools | 24 Nov 2026 | Build 25901045

Check back for additions and updates to these release notes.

## What is in the Release Notes

The release notes cover the following topics:

* [What's New](#whatsnew) 
* [Internationalization](#i18n) 
* [Compatibility Notes](#compat)
* [Resolved Issues](#resolvedissues) 
* [Known Issues](#knownissues)

## <a id="whatsnew" name="whatsnew"></a>What's New

### This release of open-vm-tools includes the following updates and various security enhancements.

*   This release resolves [CVE-2026-123918](https://www.cve.org/CVERecord?id=CVE-2026-123918). For more information on this vulnerability and its impact on Broadcom products, see [VMSA-2026-0011](https://support.broadcom.com/web/ecx/support-content-notification/-/external/content/SecurityAdvisories/0/39626).

*   This release resolves [CVE-2026-123917](https://www.cve.org/CVERecord?id=CVE-2026-123917).

#### Additional Changes.

*   New release of the Salt-Minion integration script.

    Picking up the latest release of the svtminion.sh script - version v2026.05.08.

*   Various fixes for critical issues.

*   The in-source jsmn library has been updated to version 1.1.0.

*   Please see the [Resolved Issues](#resolvedissues) and [Known Issues](#knownissues) sections below.

*   A complete list of the granular changes in the open-vm-tools 13.1.10 release is available at:

    [open-vm-tools ChangeLog](https://github.com/vmware/open-vm-tools/blob/stable-13.1.10/open-vm-tools/ChangeLog)

## <a id="i18n" name="i18n"></a>Internationalization

open-vm-tools 13.1.10 is available in the following languages:

* English
* French
* Japanese
* Spanish

## <a id="compat" name="compat"></a>Compatibility Notes

**VMware Product and Hardware Version Compatibility**

This release of open-vm-tools is compatible with all supported versions of VMware products and with different hardware versions supported by VMware products.  For more information about the officially supported VMware product compatibility, see the [Broadcom Interoperability Matrix](https://interopmatrix.broadcom.com/Interoperability).

The Broadcom Product Interoperability Matrix provides details about the compatibility of the current and earlier versions of VMware Products.

**Guest Operating System Compatibility**

This release of open-vm-tools is compatible with a wide range of guest OS versions supported by VMware products. For more information about the officially supported Linux guest OS versions, see the Broadcom knowledge base article [313371](https://knowledge.broadcom.com/external/article/313371).

Use the Broadcom Compatibility Guide to find specific information about:

*  [Guest operating system versions officially supported by VMware products](https://compatibilityguide.broadcom.com/search?program=software&persona=live&column=osVendors&order=asc).

*  [Guest operating systems supported for customization](https://compatibilityguide.broadcom.com/search?program=software&persona=live&customization=Guest+Customization&column=osVendors&order=asc).

## <a id="resolvedissues" name ="resolvedissues"></a> Resolved Issues

*   **This release resolves CVE-2026-123918.**

    For more information on this vulnerability and its impact on Broadcom products, see [VMSA-2026-0011](https://support.broadcom.com/web/ecx/support-content-notification/-/external/content/SecurityAdvisories/0/39626).

    open-vm-tools contains a denial-of-service vulnerability in the VGAuth service. The severity of this issue is in the Moderate severity range with a maximum CVSSv3 base score of 5.5 - CVSS:3.1/AV:L/AC:L/PR:L/UI:N/S:U/C:N/I:N/A:H

    A malicious local actor with non-administrative privileges on a guest VM may exploit this issue to exhaust the memory of the VGAuth service, resulting in a denial-of-service condition.

    A patch for earlier versions of open-vm-tools is available at [CVE-2026-123918.patch](https://github.com/vmware/open-vm-tools/tree/CVE-2026-123918.patch).

*   **This release resolves CVE-2026-123917.**

    open-vm-tools contains a denial-of-service vulnerability in the VGAuth service. The severity of this issue is in the Moderate severity range with a maximum CVSSv3 base score of 5.5 - CVSS:3.1/AV:L/AC:L/PR:L/UI:N/S:U/C:N/I:N/A:H

    A malicious local actor with non-administrative privileges on a guest VM may exploit this issue to crash the VGAuth service resulting in a denial-of-service condition.

    A patch for earlier versions of open-vm-tools is available at [CVE-2026-123917.patch](https://github.com/vmware/open-vm-tools/tree/CVE-2026-123917.patch).

*   **Various security hardening fixes.**

## <a id="knownissues" name="knownissues"></a>Known Issues

*   **Shared Folders mount is unavailable on Linux VM.**

    If the **Shared Folders** feature is enabled on a Linux VM while it is powered off, the shared folders mount is not available on restart.

    Note: This issue is applicable to open-vm-tools running on VMware Workstation and VMware Fusion.

    Workaround:

    If the VM is powered on, disable and enable the **Shared Folders** feature from the interface. For resolving the issue permanently, edit **/etc/fstab** and add an entry to mount the Shared Folders automatically on boot.  For example, add the line:

    <tt>vmhgfs-fuse   /mnt/hgfs    fuse    defaults,allow_other    0    0</tt>

    For more information on how to configure open-vm-tools Shared Folders, see [KB 60262](https://knowledge.broadcom.com/external/article?legacyId=60262).
