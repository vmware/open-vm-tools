/*********************************************************
 * Copyright (c) 2011-2026 Broadcom. All Rights Reserved.
 * The term "Broadcom" refers to Broadcom Inc. and/or its subsidiaries.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation version 2.1 and no later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the Lesser GNU General Public
 * License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA.
 *
 *********************************************************/

/*
 * vmblockmounter.c --
 *
 *      Helper app for mounting vmblock filesystem on FreeBSD.
 *      Linux does not need it as it knows how to mount pseudo-filesystems
 *      without a helper program.
 */

#define _GNU_SOURCE

/*
 * This program only runs on FreeBSD
 */
#if !defined(__FreeBSD__)
#error "Only FreeBSD"
#endif

#include <ctype.h>
#include <errno.h>
#include <getopt.h>
#include <sys/uio.h>
#include <sys/param.h>
#include <sys/sysctl.h>
#include <util.h>
#include <sys/mount.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>

#include "vm_basic_types.h"
#include "vm_basic_defs.h"
#include "vm_assert.h"
#include "vmblock.h"
#include "vmblockmounter_version.h"
#include "vmcheck.h"

#include "vm_version.h"
#include "embed_version.h"

VM_EMBED_VERSION(VMBLOCKMOUNTER_VERSION_STRING);

#define LOG(format, ...) (beVerbose ? printf(format, ##__VA_ARGS__) : 0)
/*
 * TARGET_DIR is originally defined in bora/modules/vmblock/fuse/fsops.h.
 * The definition here must be the same as the original definition.
 */
#define TARGET_DIR "/tmp/VMwareDnD"

static char *thisProgram;
static char *thisProgramBase;
static Bool beVerbose = FALSE;

/*
 *-----------------------------------------------------------------------------
 *
 * PrintVersion --
 *
 *    Displays version.
 *
 * Results:
 *    None.
 *
 * Side effects:
 *    None.
 *
 *-----------------------------------------------------------------------------
 */

static void
PrintVersion(void)
{
   printf("%s version: %s\n", thisProgramBase, VMBLOCKMOUNTER_VERSION_STRING);
}


/*
 *-----------------------------------------------------------------------------
 *
 * PrintUsage --
 *
 *    Displays usage for the vmblock mounting utility.
 *
 * Results:
 *    None.
 *
 * Side effects:
 *    None.
 *
 *-----------------------------------------------------------------------------
 */

static void
PrintUsage(FILE *fd)   // IN: File stream to use for output
{
   fprintf(fd, "Usage: %s <source> <dir> [-o <options>]\n", thisProgramBase);
   fprintf(fd, "Mount the vmblock filesystem at given mount point.\n");
   fprintf(fd, "\n");
   fprintf(fd, "This command is intended to be run from within /bin/mount by\n");
   fprintf(fd, "passing the option '-t %s'. For example:\n", VMBLOCK_FS_NAME);
   fprintf(fd, "  mount -t %s /tmp/VMwareDnD /var/run/vmblock\n",
           VMBLOCK_FS_NAME);
}


/*
 *******************************************************************************
 * OpenPathSegments --
 *
 * Open a directory path segment by segment.
 *
 * @param[in]   path           The path of a file to be opened.
 * @param[in]   flag           The flag of open.
 *
 * @return a directory descriptor on success, -1 on failure.
 * Please note: the returned value is the descriptor of a directory, not a file.
 *              if the last segment of the path is a file, error is returned.
 *******************************************************************************
 */

static int
OpenPathSegments(const char* path, // IN
                 int flags)        // IN
{
   char *pathDup;
   char *restPath;
   /*
    * AT_FDCWD is a special constant used in C programming on POSIX-compliant
    * operating systems (like Linux). It stands for "At File Descriptor Current
    * Working Directory."
    * If pathname is relative and curDirFd is the special value AT_FDCWD, then
    * pathname is interpreted relative to the current working directory of the
    * calling process.
    */
   int curDirFd = AT_FDCWD;
   int subDirFd;
   char *pathSeg;

   ASSERT(path);
   /* Check empty path */
   if (*path == '\0') {
      fprintf(stderr, "Error: path is empty. Wrong path!\n");
      return -1;
   }

   pathDup =  strdup(path);
   if (pathDup == NULL) {
      fprintf(stderr,
              "Error: no memory for duplicating path '%s' (%d)\n",
              path, errno);
      return -1;
   }

   restPath = pathDup;
   /* Handle absolute path */
   if (restPath[0] == DIRSEPC) {
      curDirFd = open(DIRSEPS, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
      if (curDirFd == -1) {
         fprintf(stderr,
                 "Error: open root directory failed (%d) for path (%s)\n",
                 errno, path);
         free(pathDup);
         return -1;
      }
      ++restPath;
   }

   pathSeg = strtok_r(restPath, DIRSEPS, &restPath);
   if (pathSeg == NULL) {
      fprintf(stderr,"Error: path '%s' is root. Not allowed.\n", path);
      free(pathDup);
      return -1;
   }

   while (pathSeg != NULL) {
      subDirFd = openat(curDirFd, pathSeg, flags | O_DIRECTORY | O_CLOEXEC);
      if (curDirFd != AT_FDCWD) {
         close(curDirFd);
      }
      curDirFd = subDirFd;
      if (subDirFd == -1) {
         fprintf(stderr, "Error: open dir '%s' (%s) failed (%d)\n",
                 pathSeg, path, errno);
         break;
      }

      pathSeg = strtok_r(NULL, DIRSEPS, &restPath);
   }

   free(pathDup);
   return curDirFd;
}


/*
 *-----------------------------------------------------------------------------
 *
 * MountToDirFd --
 *
 *    Mount to a directory using the dir handle of mount point.
 *
 * @param[in]   mountPointFd  The handle of the dir used as mount point.
 * @param[in]   fstype        The type of the file system to be mounted.
 * @param[in]   sourceDir     The target directory containing the file system.
 *
 * Results:
 *    0 if  succeed; otherwise -1 if failed.
 *
 * Side effects:
 *    Current dir may be changed.
 *
 *-----------------------------------------------------------------------------
 */

static int
MountToDirFd(int mountPointFd, // IN
             char *fstype,     // IN
             char *sourceDir)  // IN
{
   int currentDirFd = -1;
   int result = -1;

   currentDirFd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
   if (currentDirFd < 0) {
      fprintf(stderr, "Error: open current dir failed.\n");
      return -1;
   }

   if (fchdir(mountPointFd) < 0) {
      fprintf(stderr, "Error: enter mount point dir failed.\n");
      close(currentDirFd);
      return -1;
   }

   {
      struct iovec iov[] = {
         { .iov_base = "fstype",  .iov_len = sizeof "fstype" },
         { .iov_base = fstype,    .iov_len = strlen(fstype) + 1 },
         { .iov_base = "fspath",  .iov_len = sizeof "fspath" },
         { .iov_base = "."     ,  .iov_len = sizeof "." },
         { .iov_base = "target",  .iov_len = sizeof "target" },
         { .iov_base = sourceDir, .iov_len = strlen(sourceDir) + 1 }
      };
      result = nmount(iov, ARRAYSIZE(iov), MNT_NOSUID);
      if (result) {
         perror("Error: mount filesystem failed");
      }
   }

   fchdir(currentDirFd);
   close(currentDirFd);
   return result;
}


/*-----------------------------------------------------------------------------
 *
 * main --
 *
 *    Main entry point. Parses the mount options received, makes a call to
 *    mount(2), and handles the results.
 *
 * Results:
 *    Zero on success, non-zero on failure.
 *
 * Side effects:
 *    May mount a vmblock filesystem.
 *
 *-----------------------------------------------------------------------------
 */

int
main(int argc,          // IN
     char *argv[])      // IN
{
   int c;
   int i;
   int result = EXIT_FAILURE;
   int mntRes = -1;
   struct stat statBuf;
   char *sourceDir;
   int sourceDirLen = 0;
   char *realSourceDir;
   char *mountPoint;
   int mountPointLen = 0;
   char *realMountPoint;
   int mountPointFd;

   thisProgram = argv[0];
   /* Compute the base name of the program, too. */
   thisProgramBase = strrchr(thisProgram, '/');
   if (thisProgramBase != NULL) {
      thisProgramBase++;
   } else {
      thisProgramBase = thisProgram;
   }

   /*
    * check setuid. Non-root user cannot run this program if this program's
    * effective UID is root
    */
   if (geteuid() == 0 && getuid() != 0) {
      fprintf(stderr,
              "the \"%s\" must be run by root.\n", thisProgramBase);
      goto out;
   }

   uint32 version;
   uint32 type;

   if (!VmCheck_IsVirtualWorld()) {
      fprintf(stderr, "VmCheck_IsVirtualWorld failed\n");
      goto out;
   }
   if (!VmCheck_GetVersion(&version, &type)) {
      fprintf(stderr, "VmCheck_GetVersion failed.\n");
      goto out;
   }
   if (type == VMX_TYPE_SCALABLE_SERVER) {
      fprintf(stderr, "Error: %s is not supported on ESX platform.\n",
              thisProgramBase);
      goto out;
   }

   while ((c = getopt(argc, argv, "hvV")) != -1) {
      switch (c) {
      case 'h':
         PrintUsage(stdout);
         result = EXIT_SUCCESS;
         goto out;

      case 'v':
         beVerbose = TRUE;
         break;

      case 'V':
         PrintVersion();
         result = EXIT_SUCCESS;
         goto out;

      case '?':
      default:
         PrintUsage(stderr);
         goto out;
      }
   }

   LOG("Original command line: \"%s", thisProgram);
   for (i = 1; i < argc; i++) {
      LOG(" %s", argv[i]);
   }
   LOG("\"\n");

   /* After getopt_long(3), optind is the first non-option argument. */
   if (argc != optind + 2) {
      fprintf(stderr, "Error: invalid number of arguments\n");
      PrintUsage(stderr);
      goto out;
   }

   sourceDir = argv[optind];
   mountPoint = argv[optind + 1];

   /* remove last char if it is '/' */
   sourceDirLen = strlen(sourceDir);
   if (sourceDirLen < sizeof(TARGET_DIR) - 1) {
       fprintf(stderr, "Error: wrong source dir: %s\n", sourceDir);
       goto out;
   }
   if (sourceDir[sourceDirLen-1] == DIRSEPC) {
       sourceDir[sourceDirLen-1] = '\0';
       --sourceDirLen;
   }

   mountPointLen = strlen(mountPoint);
   if (mountPointLen < sizeof(VMBLOCK_MOUNT_POINT) - 1) {
      fprintf(stderr, "Error: wrong mount point: %s\n", mountPoint);
      goto out;
   }
   if (mountPoint[mountPointLen-1] == DIRSEPC) {
      mountPoint[mountPointLen-1] = '\0';
      --mountPointLen;
   }

   /* Do some confidence checks on our desired mount point. */

   if (strcmp(mountPoint, VMBLOCK_MOUNT_POINT) != 0) {
      fprintf(stderr,
              "Error: mount point \"%s\" is not \"%s\"\n",
              mountPoint, VMBLOCK_MOUNT_POINT);
      goto out;
   }

   realMountPoint = realpath(mountPoint, NULL);
   if (realMountPoint == NULL) {
      fprintf(stderr,
              "Error: mount point \"%s\" cannot be resolved.\n", mountPoint);
      goto out;
   }
   if (strcmp(mountPoint, realMountPoint) != 0) {
      fprintf(stderr,
              "Error: mount point \"%s\" is actually \"%s\". Has symlink.\n",
              mountPoint, realMountPoint);
      free(realMountPoint);
      goto out;
   }
   free(realMountPoint);

   if (stat(mountPoint, &statBuf)) {
      perror("Error: cannot stat mount point");
      goto out;
   }

   if (S_ISDIR(statBuf.st_mode) == 0) {
      fprintf(stderr,
              "Error: mount point \"%s\" is not a directory\n", mountPoint);
      goto out;
   }

   if (access(mountPoint, R_OK | W_OK | X_OK) < 0) {
      fprintf(stderr,
              "Error: requires read, write and execute permissions to mount "
              "point \"%s\"\n", mountPoint);
      goto out;
   }

   /* Do the same checks on the source directory. */

   if (strcmp(sourceDir, TARGET_DIR) != 0) {
      fprintf(stderr,
              "Error: source dir \"%s\" is not \"%s\"\n",
              sourceDir, TARGET_DIR);
      goto out;
   }

   realSourceDir = realpath(sourceDir, NULL);
   if (realSourceDir == NULL) {
      fprintf(stderr,
              "Error: source dir \"%s\" cannot be resolved.\n", sourceDir);
      goto out;
   }
   if (strcmp(sourceDir, realSourceDir) != 0) {
      fprintf(stderr,
              "Error: source dir \"%s\" is actually \"%s\". Has symlink.\n",
              sourceDir, realSourceDir);
      free(realSourceDir);
      goto out;
   }
   free(realSourceDir);

   if (stat(sourceDir, &statBuf)) {
      perror("Error: cannot stat source directory");
      goto out;
   }

   if (S_ISDIR(statBuf.st_mode) == 0) {
      fprintf(stderr, "Error: source \"%s\" is not a directory\n", sourceDir);
      goto out;
   }

   if (access(sourceDir, R_OK | X_OK) < 0) {
      fprintf(stderr, "Error: requires read and execute permissions to source "
              "\"%s\"\n", sourceDir);
      goto out;
   }

   mountPointFd = OpenPathSegments(mountPoint, O_RDONLY | O_NOFOLLOW);
   if (mountPointFd < 0) {
      fprintf(stderr,
              "Error: open mount point \"%s\" failed.\n",
              mountPoint);
      goto out;
   }

   /* Go! */
   mntRes = MountToDirFd(mountPointFd, VMBLOCK_FS_NAME, sourceDir);
   if (mntRes < 0) {
      /* error */
      fprintf(stderr, "Error: cannot mount filesystem");
      close(mountPointFd);
      goto out;
   }

   close(mountPointFd);
   result = EXIT_SUCCESS;

out:
   return result;
}
