struct sdesc {
	struct shash_desc shash;
	char ctx[];
};

static struct sdesc *init_sdesc(struct crypto_shash *alg)
{
	struct sdesc *sdesc;
	int size;

	size = sizeof(struct shash_desc) + crypto_shash_descsize(alg);
	sdesc = kzalloc(size, GFP_KERNEL);
	if (!sdesc)
		return ERR_PTR(-ENOMEM);
	sdesc->shash.tfm = alg;
	return sdesc;
}

static int calc_hash(struct crypto_shash *alg, const unsigned char *data, unsigned int datalen, unsigned char *digest)
{
	struct sdesc *sdesc;
	int ret;

	sdesc = init_sdesc(alg);
	if (IS_ERR(sdesc)) {
		pr_info("can't alloc sdesc\n");
		return PTR_ERR(sdesc);
	}

	ret = crypto_shash_digest(&sdesc->shash, data, datalen, digest);
	kfree(sdesc);
	return ret;
}

static int ksu_sha256(const unsigned char *data, unsigned int datalen, unsigned char *digest)
{
	struct crypto_shash *alg;
	char *hash_alg_name = "sha256";
	int ret;

	alg = crypto_alloc_shash(hash_alg_name, 0, 0);
	if (IS_ERR(alg)) {
		pr_info("can't alloc alg %s\n", hash_alg_name);
		return PTR_ERR(alg);
	}
	ret = calc_hash(alg, data, datalen, digest);
	crypto_free_shash(alg);
	return ret;
}

static bool read_exact(struct file *fp, void *buffer, size_t size, loff_t *pos, loff_t end)
{
	if (*pos < 0 || *pos > end || size > (size_t)(end - *pos))
		return false;

	return kernel_read(fp, buffer, size, pos) == (ssize_t)size;
}

static bool read_length_prefixed_end(struct file *fp, loff_t *pos, loff_t container_end, loff_t *value_end)
{
	u32 length;

	if (!read_exact(fp, &length, sizeof(length), pos, container_end))
		return false;
	if (length > INT_MAX || length > (u64)(container_end - *pos))
		return false;

	*value_end = *pos + length;
	return true;
}

struct ksu_manager_certificate {
	unsigned int size;
	const char *sha256;
	enum ksu_manager_type type;
};

static const struct ksu_manager_certificate manager_certificates[] = {
	// dummy.keystore
	{ 0x363, "4359c171f32543394cbc23ef908c4bb94cad7c8087002ba164c8230948c21549", KSU_MANAGER_XXSU },
	// tiann/KernelSU
	{ EXPECTED_SIZE, EXPECTED_HASH, KSU_MANAGER_XXSU },
	// KOWX712/KernelSU
	{ 0x375, "484fcba6e6c43b1fb09700633bf2fb4758f13cb0b2f4457b80d075084b26c588", KSU_MANAGER_XXSU },
	// midori01/KernelSU
	{ 0x368, "b9ee6759de4794f954883458b722b97ae6527cb7709a051db9a2348c0eea1e42", KSU_MANAGER_XXSU },
	// KernelSU-Next/KernelSU-Next
	{ 0x3e6, "79e590113c4c4c0c222978e413a5faa801666957b1212a328e46c00c69821bf7", KSU_MANAGER_KSUN },
	// RapliVx/KernelSU (MamboSU)
	{ 0x384, "a9462b8b98ea1ca7901b0cbdcebfaa35f0aa95e51b01d66e6b6d2c81b97746d8", KSU_MANAGER_XXSU },
	// Baka-SU/BakaSU (ReSukiSU release signing key)
	{ 0x377, "d3469712b6214462764a1d8d3e5cbe1d6819a0b629791b9f4101867821f1df64", KSU_MANAGER_BKSU },
	// LyraVoid/FinaSU
	{ 0x2cc, "2d89b50aaf1db013c2b6738f973f48b62ea21a3a8d7216bfec3521065d448458", KSU_MANAGER_FINASU },
	// KazeSU/KazeSU
	{ 0x51c, "d91ed440459ff575f9bbdb0b294f8d679b1591a37538aafcf1d0073da5dbe968", KSU_MANAGER_KAZESU },
	// SukiSU-Ultra/SukiSU-Nova
	{ 0x35c, "947ae944f3de4ed4c21a7e4f7953ecf351bfa2b36239da37a34111ad29993eef", KSU_MANAGER_SUKISU },
};

static enum ksu_manager_type check_block(struct file *fp, loff_t *pos, loff_t block_end)
{
	loff_t signers_end, signer_end, signed_data_end, digests_end, certificates_end;
	u32 certificate_size;

	// v2 block: signers sequence -> first signer -> signed data -> digests
	if (!read_length_prefixed_end(fp, pos, block_end, &signers_end) ||
		!read_length_prefixed_end(fp, pos, signers_end, &signer_end) ||
		!read_length_prefixed_end(fp, pos, signer_end, &signed_data_end) ||
		!read_length_prefixed_end(fp, pos, signed_data_end, &digests_end))
		return KSU_MANAGER_UNKNOWN;

	// Android validates every signer. Only single-signer manager APKs are trusted.
	if (signer_end != signers_end || signers_end != block_end)
		return KSU_MANAGER_UNKNOWN;

	*pos = digests_end;
	if (!read_length_prefixed_end(fp, pos, signed_data_end, &certificates_end) ||
		!read_exact(fp, &certificate_size, sizeof(certificate_size), pos, certificates_end))
		return KSU_MANAGER_UNKNOWN;

	if (certificate_size > INT_MAX || certificate_size > (u64)(certificates_end - *pos))
		return KSU_MANAGER_UNKNOWN;

#define CERT_MAX_LENGTH 2048
	if (certificate_size > CERT_MAX_LENGTH) {
		pr_info("cert length overlimit\n");
		return KSU_MANAGER_UNKNOWN;
	}

	char *memory __offstack(CERT_MAX_LENGTH + SHA256_DIGEST_SIZE + SHA256_DIGEST_SIZE * 2 + 1);
	char *cert = memory;
	if (!read_exact(fp, cert, certificate_size, pos, certificates_end))
		return KSU_MANAGER_UNKNOWN;

	unsigned char *digest = cert + CERT_MAX_LENGTH;
	if (ksu_sha256(cert, certificate_size, digest)) {
		pr_info("sha256 error\n");
		return KSU_MANAGER_UNKNOWN;
	}

	char *hash_str = digest + SHA256_DIGEST_SIZE;
	hash_str[SHA256_DIGEST_SIZE * 2] = '\0';

	bin2hex(hash_str, digest, SHA256_DIGEST_SIZE);
	for (size_t i = 0; i < ARRAY_SIZE(manager_certificates); i++) {
		const struct ksu_manager_certificate *certificate = &manager_certificates[i];

		if (certificate_size == certificate->size && !strcmp(certificate->sha256, hash_str))
			return certificate->type;
	}
	return KSU_MANAGER_UNKNOWN;
}

static enum ksu_manager_type check_v2_signature(char *path)
{
	unsigned char buffer[0x10] = { 0 };
	u32 cd_offset, cd_size;
	u32 zip64_locator_magic;
	u64 size_of_block, size_of_block_at_head;

	loff_t pos, pairs_end, file_size, eocd_offset;

	enum ksu_manager_type manager_type = KSU_MANAGER_UNKNOWN;
	int v2_signing_blocks = 0;

	int i;

	struct path kpath;
	if (kern_path(path, 0, &kpath))
		return KSU_MANAGER_UNKNOWN;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 5, 0) 
	if (inode_is_locked(kpath.dentry->d_inode))
#else
	if (mutex_is_locked(&kpath.dentry->d_inode->i_mutex))
#endif
	{
		pr_info("%s: inode is locked for %s\n", __func__, path);
		path_put(&kpath);
		return KSU_MANAGER_UNKNOWN;
	}

	path_put(&kpath);

	struct file *fp = ksu_filp_open_nonotify(path, O_RDONLY | O_NOATIME);
	if (IS_ERR(fp)) {
		pr_err("open %s error.\n", path);
		return KSU_MANAGER_UNKNOWN;
	}

	file_size = vfs_llseek(fp, 0, SEEK_END);
	if (file_size < 0)
		goto clean;

	// https://en.wikipedia.org/wiki/Zip_(file_format)#End_of_central_directory_record_(EOCD)
	for (i = 0;; ++i) {
		unsigned short comment_size;
		u32 magic;
		pos = file_size - i - 2;
		if (!read_exact(fp, &comment_size, sizeof(comment_size), &pos, file_size))
			goto clean;
		if (comment_size == i) {
			pos -= 22;
			if (!read_exact(fp, &magic, sizeof(magic), &pos, file_size))
				goto clean;
			if (magic == 0x06054b50) {
				eocd_offset = pos - sizeof(magic);
				break;
			}
		}
		if (i == 0xffff) {
			pr_info("error: cannot find eocd\n");
			goto clean;
		}
	}

	// reject ZIP64 before looking for a signing block
	if (eocd_offset >= 20) {
		pos = eocd_offset - 20;
		if (!read_exact(fp, &zip64_locator_magic, sizeof(zip64_locator_magic), &pos, file_size))
			goto clean;
		if (zip64_locator_magic == 0x07064b50)
			goto clean;
	}

	pos = eocd_offset + 12;
	// size of central directory
	if (!read_exact(fp, &cd_size, sizeof(cd_size), &pos, file_size))
		goto clean;
	// offset of central directory
	if (!read_exact(fp, &cd_offset, sizeof(cd_offset), &pos, file_size))
		goto clean;
	if ((u64)cd_offset > (u64)eocd_offset || (u64)cd_size != (u64)eocd_offset - cd_offset)
		goto clean;
	if (cd_offset < 0x20)
		goto clean;

	pairs_end = (loff_t)cd_offset - 0x18;
	pos = pairs_end;

	if (!read_exact(fp, &size_of_block, sizeof(size_of_block), &pos, cd_offset))
		goto clean;
	if (!read_exact(fp, buffer, sizeof(buffer), &pos, cd_offset))
		goto clean;
	if (memcmp((char *)buffer, "APK Sig Block 42", sizeof(buffer)))
		goto clean;

	if (size_of_block < 0x18 || size_of_block > INT_MAX - 0x8 || size_of_block > (u64)cd_offset - 0x8)
		goto clean;

	pos = (loff_t)cd_offset - (loff_t)size_of_block - 0x8;
	if (!read_exact(fp, &size_of_block_at_head, sizeof(size_of_block_at_head), &pos, pairs_end))
		goto clean;
	if (size_of_block_at_head != size_of_block)
		goto clean;

	// Scan every length-prefixed pair, matching AOSP's signing block parser
	// Each valid pair consumes an 8-byte length plus at least a 4-byte ID, so
	// malformed entries fail below instead of spinning in place.
	while (pos < pairs_end) {
		uint32_t id;
		u64 size_of_pair;
		loff_t pair_end;

		if (!read_exact(fp, &size_of_pair, sizeof(size_of_pair), &pos, pairs_end))
			goto invalid;
		if (size_of_pair < sizeof(id) || size_of_pair > INT_MAX || size_of_pair > (u64)(pairs_end - pos))
			goto invalid;

		pair_end = pos + (loff_t)size_of_pair;
		if (!read_exact(fp, &id, sizeof(id), &pos, pair_end))
			goto invalid;

		if (id == 0x7109871au) {
			v2_signing_blocks++;
			manager_type = check_block(fp, &pos, pair_end);
		} else if (id != 0x42726577u) { // APK verity padding
			// https://cs.android.com/android/platform/superproject/+/android-latest-release:tools/apksig/src/main/java/com/android/apksig/internal/apk/ApkSigningBlockUtils.java;l=102;drc=ebe4dfd4fd6550c949a6c7c2427484bf5e96500b
#ifdef CONFIG_KSU_DEBUG
			pr_info("Unexpected signature block id: 0x%08x\n", id);
#endif
			goto invalid;
		}
		pos = pair_end;
	}

	if (v2_signing_blocks != 1) {
#ifdef CONFIG_KSU_DEBUG
		pr_err("Unexpected v2 signature count: %d\n", v2_signing_blocks);
#endif
		manager_type = KSU_MANAGER_UNKNOWN;
	}

	goto clean;

invalid:
	manager_type = KSU_MANAGER_UNKNOWN;
clean:
	filp_close(fp, 0);

	return manager_type;
}

#ifdef CONFIG_KSU_DEBUG

int ksu_debug_manager_appid = -1;

#include "manager/manager_identity.h"

static int set_expected_size(const char *val, const struct kernel_param *kp)
{
	int rv = param_set_uint(val, kp);
	ksu_set_manager_appid(ksu_debug_manager_appid);
	pr_info("ksu_manager_appid set to %d\n", ksu_debug_manager_appid);
	return rv;
}

static struct kernel_param_ops expected_size_ops = {
	.set = set_expected_size,
	.get = param_get_uint,
};

module_param_cb(ksu_debug_manager_appid, &expected_size_ops, &ksu_debug_manager_appid, S_IRUSR | S_IWUSR);

#endif

// /data/app/XXXXX/<PACKAGE_NAME>-YYY, which contains base.apk
int get_pkg_from_apk_dir_path(char *pkg, const char *path)
{
	int len = strlen(path);
	if (len >= KSU_MAX_PACKAGE_NAME || len < 1)
		return -1;

	const char *last_slash = strrchr(path, '/');
	if (!last_slash)
		return -1;

	const char *last_hyphen = strchr(last_slash, '-');
	if (!last_hyphen)
		return -1;

	int pkg_len = last_hyphen - last_slash - 1;
	if (pkg_len >= KSU_MAX_PACKAGE_NAME || pkg_len <= 0)
		return -1;

	// Copying the package name
	memcpy(pkg, last_slash + 1, pkg_len);
	pkg[pkg_len] = '\0';

	return 0;
}

static enum ksu_manager_type detected_manager = KSU_MANAGER_UNKNOWN;

enum ksu_manager_type ksu_detect_manager_apk(char *path)
{
	return check_v2_signature(path);
}

#include "../include/ksu.h"

#ifndef KSU_KSUN_VERSION
#define KSU_KSUN_VERSION KSU_VERSION
#endif
#ifndef KSU_VERSION_FULL
#define KSU_VERSION_FULL KSU_VERSION_TAG
#endif
#ifndef KSU_KSUN_TAG
#define KSU_KSUN_TAG KSU_VERSION_TAG
#endif
#ifndef KSU_KSUN_VERSION_FULL
#define KSU_KSUN_VERSION_FULL KSU_VERSION_FULL
#endif
#ifndef KSU_BKSU_VERSION
#define KSU_BKSU_VERSION KSU_VERSION
#endif
#ifndef KSU_BKSU_TAG
#define KSU_BKSU_TAG KSU_VERSION_TAG
#endif
#ifndef KSU_BKSU_VERSION_FULL
#define KSU_BKSU_VERSION_FULL KSU_VERSION_FULL
#endif
#ifndef KSU_KAZESU_VERSION
#define KSU_KAZESU_VERSION KSU_VERSION
#endif
#ifndef KSU_KAZESU_TAG
#define KSU_KAZESU_TAG KSU_VERSION_TAG
#endif
#ifndef KSU_KAZESU_VERSION_FULL
#define KSU_KAZESU_VERSION_FULL KSU_VERSION_FULL
#endif
#ifndef KSU_FINASU_VERSION
#define KSU_FINASU_VERSION KSU_VERSION
#endif
#ifndef KSU_FINASU_TAG
#define KSU_FINASU_TAG KSU_VERSION_TAG
#endif
#ifndef KSU_FINASU_VERSION_FULL
#define KSU_FINASU_VERSION_FULL KSU_VERSION_FULL
#endif
#ifndef KSU_SUKISU_VERSION
#define KSU_SUKISU_VERSION KSU_VERSION
#endif
#ifndef KSU_SUKISU_TAG
#define KSU_SUKISU_TAG KSU_VERSION_TAG
#endif
#ifndef KSU_SUKISU_VERSION_FULL
#define KSU_SUKISU_VERSION_FULL KSU_VERSION_FULL
#endif

void ksu_set_manager_type(enum ksu_manager_type type)
{
	WRITE_ONCE(detected_manager, type);
}

enum ksu_manager_type ksu_get_manager_type(void)
{
	int type = ksu_manager_type_for_uid(current_uid().val);

	if (type >= 0)
		return (enum ksu_manager_type)type;

	return READ_ONCE(detected_manager);
}

u32 ksu_get_manager_version(void)
{
	switch (ksu_get_manager_type()) {
	case KSU_MANAGER_KSUN:
		return KSU_KSUN_VERSION;
	case KSU_MANAGER_BKSU:
		return KSU_BKSU_VERSION;
	case KSU_MANAGER_KAZESU:
		return KSU_KAZESU_VERSION;
	case KSU_MANAGER_FINASU:
		return KSU_FINASU_VERSION;
	case KSU_MANAGER_SUKISU:
		return KSU_SUKISU_VERSION;
	case KSU_MANAGER_XXSU:
	default:
		return KERNEL_SU_VERSION;
	}
}

const char *ksu_get_manager_version_tag(void)
{
	switch (ksu_get_manager_type()) {
	case KSU_MANAGER_KSUN:
		return KSU_KSUN_TAG;
	case KSU_MANAGER_BKSU:
		return KSU_BKSU_TAG;
	case KSU_MANAGER_KAZESU:
		return KSU_KAZESU_TAG;
	case KSU_MANAGER_FINASU:
		return KSU_FINASU_TAG;
	case KSU_MANAGER_SUKISU:
		return KSU_SUKISU_TAG;
	case KSU_MANAGER_XXSU:
	default:
		return KERNEL_SU_VERSION_TAG;
	}
}

const char *ksu_get_manager_version_full(void)
{
	switch (ksu_get_manager_type()) {
	case KSU_MANAGER_KSUN:
		return KSU_KSUN_VERSION_FULL;
	case KSU_MANAGER_BKSU:
		return KSU_BKSU_VERSION_FULL;
	case KSU_MANAGER_KAZESU:
		return KSU_KAZESU_VERSION_FULL;
	case KSU_MANAGER_FINASU:
		return KSU_FINASU_VERSION_FULL;
	case KSU_MANAGER_SUKISU:
		return KSU_SUKISU_VERSION_FULL;
	case KSU_MANAGER_XXSU:
	default:
		return KSU_VERSION_FULL;
	}
}

bool is_manager_apk(char *path)
{
	enum ksu_manager_type type = ksu_detect_manager_apk(path);

	if (type == KSU_MANAGER_UNKNOWN)
		return false;

	ksu_set_manager_type(type);
	return true;
}
