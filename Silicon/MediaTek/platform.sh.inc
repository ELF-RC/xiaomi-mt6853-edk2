#!/bin/bash
# MediaTek platform hooks.
#
# Overrides the generic Qualcomm-oriented hooks in Silicon/platform.sh.inc.
# MediaTek LK already provides the device tree to the payload, and the SoC has
# no FdtBlob_compat directory, so the kernel image is just BootShim + FD.

# Use the MediaTek BootShim instead of tools/BootShim. Both carry the fake
# arm64 Linux Image header that LK wants to see; this one is the variant the
# MTK port was validated with.
BOOTSHIM_DIR="${ROOTDIR}/Silicon/MediaTek/BootShim"

# Pack BootShim + FD into a gzip stream with a minimal, deterministic header
# (FLG=0, MTIME=0, OS=3). LK's decompressor is happiest with this form and it
# keeps the build reproducible.
function _mtk_gzip(){
	python3 - "$1" "$2" <<'PY'
import struct
import sys
import zlib

data = open(sys.argv[1], 'rb').read()
compressor = zlib.compressobj(9, zlib.DEFLATED, -zlib.MAX_WBITS)
deflated = compressor.compress(data) + compressor.flush()
out = (b'\x1f\x8b\x08\x00\x00\x00\x00\x00\x02\x03'
       + deflated
       + struct.pack('<I', zlib.crc32(data) & 0xffffffff)
       + struct.pack('<I', len(data) & 0xffffffff))
open(sys.argv[2], 'wb').write(out)
PY
}

function platform_build_kernel(){
	local _FV="${WORKSPACE}/Build/${DEVICE}/${_MODE}_${TOOLCHAIN}/FV"
	local _SHIM="${_FV}/${SOC_PLATFORM}_UEFI.fd-bootshim"

	cat \
		"${BOOTSHIM_DIR}/BootShim.bin" \
		"${_FV}/${SOC_PLATFORM}_UEFI.fd" \
		> "${_SHIM}" \
		||return "$?"

	_mtk_gzip "${_SHIM}" "${WORKSPACE}/uefi-${DEVICE}.img.gz" ||return "$?"
	cp "${WORKSPACE}/uefi-${DEVICE}.img.gz" "${WORKSPACE}/uefi-${DEVICE}-kernel"
}

function platform_build_bootimg(){
	local _WORK="${WORKSPACE}/bootimg_work"

	# Preferred path: repack the stock boot.img with magiskboot. This keeps the
	# exact header geometry, the stock ramdisk and the stock MediaTek DTB, and
	# reproduces the 64MB partition layout the device is used to.
	if [ -n "${BOOTIMG_TEMPLATE}" ] && [ -f "${BOOTIMG_TEMPLATE}" ] && command -v magiskboot >/dev/null 2>&1
	then
		rm -rf "${_WORK}"
		mkdir -p "${_WORK}"
		cp "${BOOTIMG_TEMPLATE}" "${_WORK}/boot.img"

		(
			cd "${_WORK}" &&
			magiskboot unpack boot.img >/dev/null &&
			cp "${WORKSPACE}/uefi-${DEVICE}-kernel" kernel &&
			magiskboot repack boot.img "${OUTDIR}/boot-${DEVICE}${EXT}.img" >/dev/null
		)||return "$?"

		rm -rf "${_WORK}"
		return 0
	fi

	# Fallback: AOSP mkbootimg with the stock cannon geometry.
	python3 "${ROOTDIR}/tools/mkbootimg.py" \
		--kernel "${WORKSPACE}/uefi-${DEVICE}-kernel" \
		--dtb "${ROOTDIR}/Platform/${VENDOR_NAME}/${SOC_PLATFORM_L}/FdtBlob/${PLATFORM_NAME}.dtb" \
		--ramdisk ramdisk \
		--base "${BOOTIMG_BASE}" \
		--kernel_offset "${BOOTIMG_KERNEL_OFFSET}" \
		--ramdisk_offset "${BOOTIMG_RAMDISK_OFFSET}" \
		--tags_offset "${BOOTIMG_TAGS_OFFSET}" \
		--dtb_offset "${BOOTIMG_DTB_OFFSET}" \
		--cmdline "${BOOTIMG_CMDLINE}" \
		--os_version "${BOOTIMG_OS_VERSION}" \
		--os_patch_level "${BOOTIMG_OS_PATCH_LEVEL}" \
		--header_version "${BOOTIMG_HEADER_VERSION}" \
		-o "${OUTDIR}/boot-${DEVICE}${EXT}.img" \
		||return "$?"
}
