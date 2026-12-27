DEFINE_MUTEX(throne_tracker_mutex);

#define DATA_PATH_LEN 384 // 384 is enough for /data/app/<package>/base.apk

static bool is_supported_manager_package(const char *pkg)
{
	return !strcmp(pkg, "me.weishu.kernelsu") ||
		!strcmp(pkg, "com.rifsxd.ksunext") ||
		!strcmp(pkg, "com.rifsxd.ksunext.dev") ||
		!strcmp(pkg, "com.resukisu.resukisu") ||
		!strcmp(pkg, "com.resukisu.resukisu.dev") ||
		!strcmp(pkg, "com.kazesu.manager");
}

static bool manager_package_matches_signature(const char *pkg, u8 signature_index)
{
	/* The Kaze release key is trusted only for its exact release package. */
	if (signature_index == KSU_SIGNATURE_INDEX_KAZESU)
		return !strcmp(pkg, "com.kazesu.manager");
	return strcmp(pkg, "com.kazesu.manager") != 0;
}

#define SYSTEM_PACKAGES_LIST_PATH "/data/system/packages.list"

struct uid_data {
	struct list_head list;
	u32 uid;
	char package[KSU_MAX_PACKAGE_NAME];
};

static bool crown_manager(const char *apk_dir, const char *apk,
			  u8 signature_index, struct list_head *uid_data)
{
	enum ksu_manager_type type = ksu_manager_type_from_signature_index(signature_index);
	char pkg[KSU_MAX_PACKAGE_NAME];
	struct uid_data *np;

	if (get_pkg_from_apk_dir_path(pkg, apk_dir) < 0) {
		pr_err("crown_manager: failed to get package name from %s\n", apk_dir);
		return false;
	}

	/* A rejected pairing is a complete scan result, not a transient failure. */
	if (!manager_package_matches_signature(pkg, signature_index))
		return true;

	list_for_each_entry (np, uid_data, list) {
		if (strncmp(np->package, pkg, KSU_MAX_PACKAGE_NAME) == 0) {
			if (ksu_pending_add(np->uid, (int)type, signature_index))
				pr_info("Crowning manager: uid=%d pkg=%s apk=%s type=%d\n",
					np->uid, pkg, apk, (int)type);
			else
				pr_info("Manager already crowned: uid=%d pkg=%s\n", np->uid, pkg);
			return true;
		}
	}

	pr_err("crown_manager: package %s not found in packages.list\n", pkg);
	return false;
}

struct data_path {
	char dirpath[DATA_PATH_LEN];
	int depth;
	struct list_head list;
};

struct my_dir_context {
	struct dir_context ctx;
	struct list_head *data_path_list;
	char *parent_dir;
	void *private_data;
	int depth;
	bool *complete;
};
// https://docs.kernel.org/filesystems/porting.html
// filldir_t (readdir callbacks) calling conventions have changed. Instead of returning 0 or -E... it returns bool now. false means "no more" (as -E... used to) and true - "keep going" (as 0 in old calling conventions). Rationale: callers never looked at specific -E... values anyway. -> iterate_shared() instances require no changes at all, all filldir_t ones in the tree converted.
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 1, 0)
#define FILLDIR_RETURN_TYPE bool
#define FILLDIR_ACTOR_CONTINUE true
#define FILLDIR_ACTOR_STOP false
#else
#define FILLDIR_RETURN_TYPE int
#define FILLDIR_ACTOR_CONTINUE 0
#define FILLDIR_ACTOR_STOP -EINVAL
#endif

static bool maybe_manager_apk_dir(const char *path)
{
	_Static_assert(sizeof(KSU_PACKAGE_NAME) < KSU_MAX_PACKAGE_NAME, "KSU_PACKAGE_NAME too long!");
	char pkg[KSU_MAX_PACKAGE_NAME];
	if (get_pkg_from_apk_dir_path(pkg, path) < 0) {
		pr_err("Failed to get package name from apk dir path: %s\n", path);
		return false;
	}

	return is_supported_manager_package(pkg);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3,19,0)
#define MY_ACTOR_CTX_ARG struct dir_context *ctx
#else
#define MY_ACTOR_CTX_ARG void *ctx_void
#endif

static FILLDIR_RETURN_TYPE my_actor(MY_ACTOR_CTX_ARG, const char *name, int namelen, loff_t off, u64 ino,
									unsigned int d_type)
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(3,19,0)
	struct dir_context *ctx = (struct dir_context *)ctx_void;
#endif
	struct my_dir_context *my_ctx = container_of(ctx, struct my_dir_context, ctx);

	// we put the apk path we collected here
	char *candidate_path = (char *)my_ctx->private_data;

	char dirpath[DATA_PATH_LEN];

	if (!strncmp(name, "..", namelen) || !strncmp(name, ".", namelen))
		return FILLDIR_ACTOR_CONTINUE; // Skip "." and ".."

	if (d_type == DT_DIR && namelen >= 8 && !strncmp(name, "vmdl", 4) && !strncmp(name + namelen - 4, ".tmp", 4)) {
		pr_info("Skipping directory: %.*s\n", namelen, name);
		return FILLDIR_ACTOR_CONTINUE; // Skip staging package
	}

	if (snprintf(dirpath, DATA_PATH_LEN, "%s/%.*s", my_ctx->parent_dir, namelen, name) >= DATA_PATH_LEN) {
		pr_err("Path too long: %s/%.*s\n", my_ctx->parent_dir, namelen, name);
		*my_ctx->complete = false;
		return FILLDIR_ACTOR_CONTINUE;
	}

	if (d_type == DT_DIR && my_ctx->depth > 0) {
		struct data_path *data = kzalloc(sizeof(struct data_path), GFP_KERNEL);

		if (!data) {
			pr_err("Failed to allocate memory for %s\n", dirpath);
			*my_ctx->complete = false;
			return FILLDIR_ACTOR_CONTINUE;
		}

		strscpy(data->dirpath, dirpath, DATA_PATH_LEN);
		data->depth = my_ctx->depth - 1;
		list_add_tail(&data->list, my_ctx->data_path_list);

		return FILLDIR_ACTOR_CONTINUE;
	}

	// now put this on candidate_path
	if (d_type == DT_REG && namelen == 8 && !memcmp(name, "base.apk", 8)) {
		if (maybe_manager_apk_dir(my_ctx->parent_dir)) {
			snprintf(candidate_path, DATA_PATH_LEN, "%s/%.*s", my_ctx->parent_dir, namelen, name);
		}
		// As soon as we met the base.apk, we can stop
		return FILLDIR_ACTOR_STOP;
	}

	return FILLDIR_ACTOR_CONTINUE;
}

// compat: https://elixir.bootlin.com/linux/v3.9/source/include/linux/fs.h#L771
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3,9,0)
#define ksu_get_magic(x) ((x)->f_inode->i_sb->s_magic)
#else
#define ksu_get_magic(x) ((x)->f_path.dentry->d_inode->i_sb->s_magic)
#endif

static noinline bool search_manager(const char *path, int depth, struct list_head *uid_data)
{
	int i;
	bool complete = true;
	struct list_head data_path_list;
	INIT_LIST_HEAD(&data_path_list);
	unsigned long data_app_magic = 0;

	char *memory __offstack(sizeof(struct data_path) + DATA_PATH_LEN);

	// First depth
	struct data_path *data = (struct data_path *)memory;
	strscpy(data->dirpath, path, DATA_PATH_LEN);
	data->depth = depth;
	list_add_tail(&data->list, &data_path_list);

	// we put the apk path we collected here
	char *candidate_path = memory + sizeof(struct data_path);
	candidate_path[0] = 0;

	for (i = depth; i >= 0; i--) {
		struct data_path *pos, *n;

		list_for_each_entry_safe (pos, n, &data_path_list, list) {
			struct my_dir_context ctx = { .ctx.actor = my_actor,
							.data_path_list = &data_path_list,
							.parent_dir = pos->dirpath,
							.private_data = candidate_path,
							.depth = pos->depth,
							.complete = &complete };
			struct file *file = ksu_filp_open_nonotify(pos->dirpath, O_RDONLY | O_NOFOLLOW | O_NOATIME | O_DIRECTORY);
			if (IS_ERR(file)) {
				pr_err("Failed to open directory: %s, err: %ld\n", pos->dirpath, PTR_ERR(file));
				complete = false;
				goto skip_iterate;
			}

			// grab magic on first folder, which is /data/app
			if (!data_app_magic) {
				if (ksu_get_magic(file)) {
					data_app_magic = ksu_get_magic(file);
					pr_info("%s: dir: %s got magic! 0x%lx\n", __func__, pos->dirpath, data_app_magic);
				} else {
					complete = false;
					filp_close(file, NULL);
					goto skip_iterate;
				}
			}
				
			if (ksu_get_magic(file) != data_app_magic) {
				/* Foreign-magic dirs are staging mounts (e.g. incremental-fs
				 * app installs), not app dirs: skip without failing the scan. */
				pr_info("%s: skip: %s magic: 0x%lx expected: 0x%lx\n", __func__, pos->dirpath, ksu_get_magic(file), data_app_magic);
				filp_close(file, NULL);
				goto skip_iterate;
			}

			candidate_path[0] = 0;
			/* Actor-stop for base.apk is -EINVAL on old filldir APIs. */
			int ret = iterate_dir(file, &ctx.ctx);
			if (ret < 0 && !(ret == -EINVAL && candidate_path[0]))
				complete = false;
			filp_close(file, NULL);

			if (!candidate_path[0])
				goto skip_iterate;

			{
				u8 signature_index;
				int status = is_manager_apk(candidate_path, &signature_index);
				if (status < 0)
					complete = false;
				if (status <= 0)
					goto skip_iterate;
				if (!crown_manager(pos->dirpath, candidate_path, signature_index, uid_data))
					complete = false;
			}

		skip_iterate:
			list_del(&pos->list);
			if (pos != data)
				kfree(pos);
		}
	}
	return complete;
}

static bool is_uid_exist(uid_t uid, char *package, void *data)
{
	struct list_head *list = (struct list_head *)data;
	struct uid_data *np;

	bool exist = false;
	list_for_each_entry (np, list, list) {
		if (np->uid == uid % PER_USER_RANGE && strncmp(np->package, package, KSU_MAX_PACKAGE_NAME) == 0) {
			exist = true;
			break;
		}
	}
	return exist;
}

/* Read the two identity fields once; never prune using a partial UID list. */
static int read_package_uids(struct file *fp, struct list_head *uid_list)
{
	char buf[KSU_MAX_PACKAGE_NAME + 32];
	loff_t pos = 0;
	size_t used = 0;
	unsigned int spaces = 0;
	char chr;
	ssize_t count;

	while ((count = kernel_read(fp, &chr, 1, &pos)) == 1) {
		if (chr != '\n') {
			if (spaces < 2) {
				if (used == sizeof(buf) - 1 || !chr)
					return -EINVAL;
				buf[used++] = chr;
				if (chr == ' ')
					spaces++;
			}
			continue;
		}

		buf[used] = '\0';
		char *tmp = buf;
		char *package = strsep(&tmp, " ");
		char *uid = strsep(&tmp, " ");
		u32 res;
		struct uid_data *data;

		if (!package || !*package || strlen(package) >= KSU_MAX_PACKAGE_NAME ||
		    !uid || !*uid || kstrtou32(uid, 10, &res))
			return -EINVAL;
		data = kzalloc(sizeof(*data), GFP_KERNEL);
		if (!data)
			return -ENOMEM;
		data->uid = res;
		strscpy(data->package, package, sizeof(data->package));
		list_add_tail(&data->list, uid_list);
		used = 0;
		spaces = 0;
	}
	if (count < 0)
		return count;
	return used || spaces ? -EINVAL : 0;
}

static void throne_tracker_fn(unsigned int flags)
{
	const char *path = flags & TRACK_THRONE_FROM_RENAMEAT ?
		SYSTEM_PACKAGES_LIST_PATH ".tmp" : SYSTEM_PACKAGES_LIST_PATH;
	struct file *fp = filp_open(path, O_RDONLY, 0);
	struct uid_data *np, *n;
	if (IS_ERR(fp)) {
		pr_err("%s: open " SYSTEM_PACKAGES_LIST_PATH " failed: %ld\n", __func__, PTR_ERR(fp));
		return;
	}

	struct list_head uid_list;
	bool scan_complete = false;
	INIT_LIST_HEAD(&uid_list);

	int ret = read_package_uids(fp, &uid_list);
	filp_close(fp, 0);
	if (ret) {
		pr_err("Incomplete packages.list scan: %d\n", ret);
		goto out;
	}

	// now update uid list
	if (flags & TRACK_THRONE_PRUNE_ONLY)
		goto prune;

	pr_info("Searching manager " KSU_PACKAGE_NAME "...\n");
	ksu_pending_reset();
	scan_complete = search_manager("/data/app", 2, &uid_list);
	if (!scan_complete)
		pr_warn("Incomplete manager scan; crowning found managers, skipping allowlist prune\n");
	/* Crown whatever was found (best-effort, like upstream); completeness
	 * only gates allowlist pruning below, never manager recognition. */
	ksu_commit_pending();
	pr_info("Search manager finished, %d manager(s) crowned\n", ksu_manager_count);
	if (!scan_complete)
		goto out;

prune:
	// then prune the allowlist
	ksu_prune_allowlist(is_uid_exist, &uid_list);
out:
	// free uid_list
	list_for_each_entry_safe (np, n, &uid_list, list) {
		list_del(&np->list);
		kfree(np);
	}	
}

static int throne_tracker_thread(void *data)
{
	unsigned int flags = (unsigned long)data;
	const struct cred *saved;

	mutex_lock(&throne_tracker_mutex);
	saved = override_creds(ksu_cred);
	throne_tracker_fn(flags);
	revert_creds(saved);
#ifdef CONFIG_KSU_SUSFS_PRIORITY_UID_FILTER
	susfs_parse_priority_app_strings();
#endif
#ifdef CONFIG_KSU_SUSFS_SUS_PATH
	susfs_parse_sus_path_app_strings();
#endif
	mutex_unlock(&throne_tracker_mutex);
	return 0;
}

void track_throne(unsigned int flags)
{
	if (flags & TRACK_THRONE_FORCE_SYNCHRONOUS) {
		throne_tracker_thread((void *)(unsigned long)flags);
		return;
	}
#ifndef CONFIG_KSU_THRONE_TRACKER_ALWAYS_THREADED
	static atomic_t first_run = ATOMIC_INIT(1);
	if (atomic_xchg(&first_run, 0)) {
		throne_tracker_thread((void *)(unsigned long)flags);
		return;
	}
#endif
	if (IS_ERR(kthread_run(throne_tracker_thread, (void *)(unsigned long)flags, "ksu_tracker")))
		pr_err("Unable to start manager tracker\n");
}

void __init ksu_throne_tracker_init()
{
	// nothing to do
}

void __exit ksu_throne_tracker_exit()
{
	// nothing to do
}
