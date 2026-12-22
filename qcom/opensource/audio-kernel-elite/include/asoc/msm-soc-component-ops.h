/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __MSM_SOC_COMPONENT_OPS_H
#define __MSM_SOC_COMPONENT_OPS_H

#include <sound/soc.h>
#include <sound/compress_driver.h>

/*
 * Component callbacks <ops>_<op> that forward to the snd_pcm_ops table
 * <ops>. Wire up only the ops the table sets: ASoC tests which component
 * callbacks exist.
 */
#define DEFINE_MSM_PCM_COMPONENT_OPS(ops)				\
static int __maybe_unused ops##_open(struct snd_soc_component *c,	\
				     struct snd_pcm_substream *s)	\
{ return ops.open(s); }							\
static int __maybe_unused ops##_close(struct snd_soc_component *c,	\
				      struct snd_pcm_substream *s)	\
{ return ops.close(s); }						\
static int __maybe_unused ops##_ioctl(struct snd_soc_component *c,	\
				      struct snd_pcm_substream *s,	\
				      unsigned int cmd, void *arg)	\
{ return ops.ioctl(s, cmd, arg); }					\
static int __maybe_unused ops##_compat_ioctl(struct snd_soc_component *c, \
					     struct snd_pcm_substream *s, \
					     unsigned int cmd, void *arg) \
{ return ops.compat_ioctl(s, cmd, arg); }				\
static int __maybe_unused ops##_hw_params(struct snd_soc_component *c,	\
					  struct snd_pcm_substream *s,	\
					  struct snd_pcm_hw_params *p)	\
{ return ops.hw_params(s, p); }						\
static int __maybe_unused ops##_hw_free(struct snd_soc_component *c,	\
					struct snd_pcm_substream *s)	\
{ return ops.hw_free(s); }						\
static int __maybe_unused ops##_prepare(struct snd_soc_component *c,	\
					struct snd_pcm_substream *s)	\
{ return ops.prepare(s); }						\
static int __maybe_unused ops##_trigger(struct snd_soc_component *c,	\
					struct snd_pcm_substream *s,	\
					int cmd)			\
{ return ops.trigger(s, cmd); }						\
static snd_pcm_uframes_t __maybe_unused					\
ops##_pointer(struct snd_soc_component *c, struct snd_pcm_substream *s)	\
{ return ops.pointer(s); }						\
static int __maybe_unused ops##_copy_user(struct snd_soc_component *c,	\
					  struct snd_pcm_substream *s,	\
					  int channel, unsigned long pos, \
					  void __user *buf,		\
					  unsigned long bytes)		\
{ return ops.copy_user(s, channel, pos, buf, bytes); }			\
static int __maybe_unused ops##_mmap(struct snd_soc_component *c,	\
				     struct snd_pcm_substream *s,	\
				     struct vm_area_struct *vma)	\
{ return ops.mmap(s, vma); }						\
static int __maybe_unused ops##_ack(struct snd_soc_component *c,	\
				    struct snd_pcm_substream *s)	\
{ return ops.ack(s); }

/* The same for a snd_compr_ops table, callbacks named <ops>_c_<op>. */
#define DEFINE_MSM_COMPR_COMPONENT_OPS(ops)				\
static int __maybe_unused ops##_c_open(struct snd_soc_component *c,	\
				       struct snd_compr_stream *s)	\
{ return ops.open(s); }							\
static int __maybe_unused ops##_c_free(struct snd_soc_component *c,	\
				       struct snd_compr_stream *s)	\
{ return ops.free(s); }							\
static int __maybe_unused ops##_c_set_params(struct snd_soc_component *c, \
					     struct snd_compr_stream *s, \
					     struct snd_compr_params *p) \
{ return ops.set_params(s, p); }					\
static int __maybe_unused ops##_c_get_params(struct snd_soc_component *c, \
					     struct snd_compr_stream *s, \
					     struct snd_codec *p)	\
{ return ops.get_params(s, p); }					\
static int __maybe_unused ops##_c_set_metadata(struct snd_soc_component *c, \
					       struct snd_compr_stream *s, \
					       struct snd_compr_metadata *m) \
{ return ops.set_metadata(s, m); }					\
static int __maybe_unused ops##_c_get_metadata(struct snd_soc_component *c, \
					       struct snd_compr_stream *s, \
					       struct snd_compr_metadata *m) \
{ return ops.get_metadata(s, m); }					\
static int __maybe_unused						\
ops##_c_set_next_track_param(struct snd_soc_component *c,		\
			     struct snd_compr_stream *s,		\
			     union snd_codec_options *o)		\
{ return ops.set_next_track_param(s, o); }				\
static int __maybe_unused ops##_c_trigger(struct snd_soc_component *c,	\
					  struct snd_compr_stream *s,	\
					  int cmd)			\
{ return ops.trigger(s, cmd); }						\
static int __maybe_unused ops##_c_pointer(struct snd_soc_component *c,	\
					  struct snd_compr_stream *s,	\
					  struct snd_compr_tstamp *t)	\
{ return ops.pointer(s, t); }						\
static int __maybe_unused ops##_c_copy(struct snd_soc_component *c,	\
				       struct snd_compr_stream *s,	\
				       char __user *buf, size_t count)	\
{ return ops.copy(s, buf, count); }					\
static int __maybe_unused ops##_c_ack(struct snd_soc_component *c,	\
				      struct snd_compr_stream *s,	\
				      size_t bytes)			\
{ return ops.ack(s, bytes); }						\
static int __maybe_unused ops##_c_get_caps(struct snd_soc_component *c, \
					   struct snd_compr_stream *s,	\
					   struct snd_compr_caps *caps)	\
{ return ops.get_caps(s, caps); }					\
static int __maybe_unused						\
ops##_c_get_codec_caps(struct snd_soc_component *c,			\
		       struct snd_compr_stream *s,			\
		       struct snd_compr_codec_caps *codec)		\
{ return ops.get_codec_caps(s, codec); }

#endif /* __MSM_SOC_COMPONENT_OPS_H */
