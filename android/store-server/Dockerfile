# Slate OS's store, served from the computer: unfs3, an NFSv3 server that is
# an ordinary process.  The kernel's nfsd would be faster, but exporting
# through it needs root on the host (exportfs, /etc/exports.d); this needs
# only docker.  Root inside the container, because Android's files belong to
# many uids and the server has to be able to give them away.
#
# And nbd-server, for the two images the tablet mounts.  A file system image
# as a file over NFS, through a loop device, loses writes on a tablet short
# of memory: the loop driver works in kernel worker threads, and there the
# NFS client gives up on an allocation instead of waiting (nfs_io_gfp_mask),
# so the write fails and the page is gone.  A network block device has no
# such path.  NFS stays for the plain files (the ramdisk, the GPU pack).
FROM alpine:3.24
RUN apk add --no-cache unfs3 nbd
COPY entry.sh /entry.sh
ENTRYPOINT ["/bin/sh", "/entry.sh"]
