#!/bin/bash
# MediaTek platform hooks.
#
# Overrides the generic Qualcomm-oriented hooks in Silicon/platform.sh.inc.
# MediaTek LK already provides the device tree to the payload, and the SoC has
# no FdtBlob_compat directory, so the kernel image is just BootShim + FD.

function platform_build_kernel(){
	local _FV="${WORKSPACE}/Build/${DEVICE}/${_MODE}_${TOOLCHAIN}/FV"

	cat \
		"${ROOTDIR}/tools/BootShim/BootShim.bin" \
		"${_FV}/${SOC_PLATFORM}_UEFI.fd" \
		> "${_FV}/${SOC_PLATFORM}_UEFI.fd-bootshim" \
		||return "$?"

	gzip -c \
		< "${_FV}/${SOC_PLATFORM}_UEFI.fd-bootshim" \
		> "${WORKSPACE}/uefi-${DEVICE}.img.gz" \
		||return "$?"

	cp "${WORKSPACE}/uefi-${DEVICE}.img.gz" "${WORKSPACE}/uefi-${DEVICE}-kernel"
}

function platform_build_bootimg(){
	# LK expects the stock MediaTek DTB container in the boot image's dtb
	# field (same file the stock ROM build passes via BOARD_PREBUILT_DTBIMAGE).
	python3 "${ROOTDIR}/tools/mkbootimg.py" \
		--kernel "${WORKSPACE}/uefi-${DEVICE}-kernel" \
		--dtb "${ROOTDIR}/Platform/${VENDOR_NAME}/${SOC_PLATFORM_L}/FdtBlob/${PLATFORM_NAME}.dtb" \
		--ramdisk ramdisk \
		--kernel_offset 0x00000000 \
		--ramdisk_offset 0x00000000 \
		--tags_offset 0x00000000 \
		--os_version "${BOOTIMG_OS_VERSION}" \
		--os_patch_level "${BOOTIMG_OS_PATCH_LEVEL}" \
		--header_version "${BOOTIMG_HEADER_VERSION}" \
		-o "${OUTDIR}/boot-${DEVICE}${EXT}.img" \
		||return "$?"
}
