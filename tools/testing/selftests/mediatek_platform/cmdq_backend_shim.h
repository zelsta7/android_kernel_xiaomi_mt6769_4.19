/* SPDX-License-Identifier: GPL-2.0 */
/* Only the mailbox object layout/ops identities are shimmed. The capability
 * function itself is extracted unchanged from the production controller. */
#ifndef CMDQ_BACKEND_SHIM_H
#define CMDQ_BACKEND_SHIM_H
struct mbox_chan_ops { int cookie; };
struct mbox_controller { const struct mbox_chan_ops *ops; };
struct mbox_chan { struct mbox_controller *mbox; };
static const struct mbox_chan_ops cmdq_mbox_chan_ops = { 0 };
/* Deliberately identical contents: only native object identity may pass. */
static const struct mbox_chan_ops secure_ops = { 0 };
static const struct mbox_chan_ops bridge_ops = { 0 };
static const struct mbox_chan_ops unknown_ops = { 0 };
static struct mbox_controller native_controller = { &cmdq_mbox_chan_ops };
static struct mbox_chan native_channel = { &native_controller };
/* BACKEND_HELPER_C */
#endif
