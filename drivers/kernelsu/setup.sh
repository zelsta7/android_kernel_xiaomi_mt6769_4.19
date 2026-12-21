#!/bin/sh
# xxKSU integration helper for non-GKI kernel trees.
#
#   sh setup.sh              # clone/update the xxKSU tree and hook it into this kernel source
#   sh setup.sh <ref>        # same, but check out <ref> (branch, tag or commit) instead of main
#   sh setup.sh --cleanup    # revert everything this script did
#
# Source tree: https://github.com/zelsta7/KernelSU-manip
set -eu

REPO_URL="https://github.com/zelsta7/KernelSU-manip"
REPO_BRANCH="main"
SRC_DIR="KernelSU"

GKI_ROOT=$(pwd)

display_usage() {
    cat <<EOF
Usage: $0 [--cleanup | <commit-or-tag>] [-h]

  (no args)         Clone or update xxKSU and integrate it into this kernel source.
  <commit-or-tag>   Same, but check out the given ref instead of '$REPO_BRANCH'.
  --cleanup         Revert the Makefile/Kconfig edits and remove the clone.
  -h, --help        Show this help.

Repository: $REPO_URL
Branch:     $REPO_BRANCH   (universal: KernelSU / KernelSU-Next / BakaSU / KazeSU)
            kazesu         (KazeSU only, UAPI 7)
EOF
}

initialize_variables() {
    if test -d "$GKI_ROOT/common/drivers"; then
        DRIVER_DIR="$GKI_ROOT/common/drivers"
    elif test -d "$GKI_ROOT/drivers"; then
        DRIVER_DIR="$GKI_ROOT/drivers"
    else
        echo '[ERROR] "drivers/" directory not found. Run this from your kernel source root.'
        exit 127
    fi

    DRIVER_MAKEFILE="$DRIVER_DIR/Makefile"
    DRIVER_KCONFIG="$DRIVER_DIR/Kconfig"
    # The driver tree lives next to the kernel source, not inside it, so the
    # kernel tree stays clean in `git status`.
    SRC_PATH="$GKI_ROOT/$SRC_DIR"
}

# Reverts modifications made by this script
perform_cleanup() {
    echo "[+] Cleaning up..."
    if [ -L "$DRIVER_DIR/kernelsu" ]; then
        rm -f "$DRIVER_DIR/kernelsu" && echo "[-] Symlink removed."
    fi
    if [ -f "$DRIVER_MAKEFILE" ] && grep -q '^obj-$(CONFIG_KSU) += kernelsu/$' "$DRIVER_MAKEFILE"; then
        sed -i '/^obj-\$(CONFIG_KSU) += kernelsu\/$/d' "$DRIVER_MAKEFILE" && echo "[-] Makefile reverted."
    fi
    if [ -f "$DRIVER_KCONFIG" ] && grep -q 'drivers/kernelsu/Kconfig' "$DRIVER_KCONFIG"; then
        sed -i '/drivers\/kernelsu\/Kconfig/d' "$DRIVER_KCONFIG" && echo "[-] Kconfig reverted."
    fi
    if [ -d "$SRC_PATH" ]; then
        rm -rf "$SRC_PATH" && echo "[-] $SRC_DIR directory deleted."
    fi
    # Leftover clone from the old manipvlator-based script.
    if [ -d "$GKI_ROOT/KernelSU-manip" ]; then
        rm -rf "$GKI_ROOT/KernelSU-manip" && echo "[-] Legacy KernelSU-manip directory deleted."
    fi
}

# Sets up or updates the xxKSU driver tree
setup_kernelsu() {
    ref="${1:-$REPO_BRANCH}"
    echo "[+] Setting up xxKSU from $REPO_URL ($ref)..."

    if [ -d "$SRC_PATH/.git" ]; then
        git -C "$SRC_PATH" remote set-url origin "$REPO_URL"
    else
        git clone "$REPO_URL" "$SRC_PATH" && echo "[+] Repository cloned."
    fi

    git -C "$SRC_PATH" fetch --tags --prune origin
    if [ -n "$(git -C "$SRC_PATH" status --porcelain)" ]; then
        git -C "$SRC_PATH" stash push -m "setup.sh $(date +%s)" && echo "[-] Stashed local changes."
    fi

    if git -C "$SRC_PATH" rev-parse --verify --quiet "origin/$ref" >/dev/null; then
        git -C "$SRC_PATH" checkout -B "$ref" "origin/$ref" && echo "[-] Checked out branch $ref."
    else
        git -C "$SRC_PATH" checkout --detach "$ref" && echo "[-] Checked out $ref (detached)."
    fi

    # Keep custom commits: tags in this fork point at upstream KernelSU, so a
    # tag checkout would silently drop the multi-manager patches. Branch it is.
    rel=$(realpath --relative-to="$DRIVER_DIR" "$SRC_PATH/kernel")
    ln -sfn "$rel" "$DRIVER_DIR/kernelsu" && echo "[+] Symlink created: drivers/kernelsu -> $rel"

    if ! grep -q '^obj-$(CONFIG_KSU) += kernelsu/$' "$DRIVER_MAKEFILE"; then
        printf '\nobj-$(CONFIG_KSU) += kernelsu/\n' >> "$DRIVER_MAKEFILE"
        echo "[+] Modified Makefile."
    fi
    if ! grep -q 'source "drivers/kernelsu/Kconfig"' "$DRIVER_KCONFIG"; then
        sed -i '/^endmenu/i source "drivers/kernelsu/Kconfig"' "$DRIVER_KCONFIG"
        echo "[+] Modified Kconfig."
    fi

    echo '[+] Done. Enable CONFIG_KSU in your defconfig and rebuild.'
}

# Process command-line arguments
if [ "$#" -eq 0 ]; then
    initialize_variables
    setup_kernelsu
elif [ "$1" = "-h" ] || [ "$1" = "--help" ]; then
    display_usage
elif [ "$1" = "--cleanup" ]; then
    initialize_variables
    perform_cleanup
else
    initialize_variables
    setup_kernelsu "$1"
fi
