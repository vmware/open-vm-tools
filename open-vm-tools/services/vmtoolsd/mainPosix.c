/*********************************************************
 * Copyright (c) 2008-2026 Broadcom. All Rights Reserved.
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

/**
 * @file mainPosix.c
 *
 *    Service entry point for the POSIX version of the tools daemon.
 */


#include "toolsCoreInt.h"
#include <locale.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include "file.h"
#include "guestApp.h"
#include "hostinfo.h"
#include "su.h"
#include "system.h"
#include "unicode.h"
#include "util.h"
#include "vmcheck.h"
#include "vmware/tools/log.h"
#include "vmware/tools/i18n.h"
#include "vmware/tools/utils.h"

#if !defined(__APPLE__)
#include "vm_version.h"
#include "embed_version.h"
#include "vmtoolsd_version.h"
VM_EMBED_VERSION(VMTOOLSD_VERSION_STRING);
#endif

static ToolsServiceState gState = { NULL, };

extern char **environ;

/**
 * Reloads the service configuration - including forcing rotation of log
 * files by reinitializing the logging subsystem.
 *
 * @param[in]  info     Unused.
 * @param[in]  data     Service state.
 *
 * @return TRUE
 */

static gboolean
ToolsCoreSigHUPCb(const siginfo_t *info,
                  gpointer data)
{
   ToolsCore_ReloadConfig(data, TRUE);
   return TRUE;
}


/**
 * Handles a signal that would terminate the process. Asks the main loop
 * to exit nicely.
 *
 * @param[in]  info     Unused.
 * @param[in]  data     Pointer to the main loop to be stopped.
 *
 * @return FALSE
 */

static gboolean
ToolsCoreSigHandler(const siginfo_t *info,
                    gpointer data)
{
   g_main_loop_quit((GMainLoop *)data);
   return FALSE;
}


/**
 * Handles a USR1 signal; logs the current service state.
 * Also shutdown rpc connection so we can do tools upgrade.
 *
 * @param[in]  info     Unused.
 * @param[in]  data     Unused.
 *
 * @return TRUE
 */

static gboolean
ToolsCoreSigUsrHandler(const siginfo_t *info,
                       gpointer data)
{
   ToolsCore_DumpState(&gState);

   if (TOOLS_IS_USER_SERVICE(&gState.ctx)) {
      g_info("Shutting down guestrpc on signal USR1 ...\n");
      g_signal_emit_by_name(gState.ctx.serviceObj,
                            TOOLS_CORE_SIG_NO_RPC,
                            &gState.ctx);
      RpcChannel_Destroy(gState.ctx.rpc);
      gState.ctx.rpc = NULL;
   }

   return TRUE;
}


/**
 * Perform (optional) work before or after running the main loop.
 *
 * @param[in]  state    Service state.
 * @param[in]  before   TRUE if before running the main loop, FALSE if after.
 */

static void
ToolsCoreWorkAroundLoop(ToolsServiceState *state,
                        gboolean before)
{
#ifdef __APPLE__
   if (state->mainService) {
      char *libDir = GuestApp_GetInstallPath();
      char *argv[] = {
         NULL,
         before ? "--startInternal" : "--stopInternal",
         NULL,
      };

      if (!libDir) {
         g_error("Failed to retrieve libDir.\n");
      }

      argv[0] = g_strdup_printf("%s/services.sh", libDir);
      free(libDir);
      if (!argv[0]) {
         g_error("Failed to construct argv[0].\n");
      }

      g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL);
      free(argv[0]);
   }
#endif
}


/**
 * Tools function to set close-on-exec flg for the fd.
 *
 * @param[in] fd   open file descriptor.
 *
 * @return TRUE on success, FALSE otherwise.
 */

static gboolean
ToolsSetCloexecFlag(int fd)
{
   int flags;

   if (fd == -1) {
      /* fd is not present, no need to manipulate */
      return TRUE;
   }

   flags = fcntl(fd, F_GETFD, 0);
   if (flags < 0) {
      g_printerr("Couldn't get the flags set for fd %d, error %u.", fd, errno);
      return FALSE;
   }
   flags |= FD_CLOEXEC;
   if (fcntl(fd, F_SETFD, flags) < 0) {
      g_printerr("Couldn't set close-on-exec for fd %d, error %u.", fd, errno);
      return FALSE;
   }

   return TRUE;
}


/**
 * Tools function to close the fds.
 */

static void
ToolsCloseFds(void)
{
   if (gState.ctx.blockFD != -1) {
      close(gState.ctx.blockFD);
      gState.ctx.blockFD = -1;
   }

   /*
    * uinputFD will be available only for wayland.
    */
   if (gState.ctx.uinputFD != -1) {
      close(gState.ctx.uinputFD);
      gState.ctx.uinputFD = -1;
   }

   if (gState.ctx.envFD != -1) {
      close(gState.ctx.envFD);
      gState.ctx.envFD = -1;
   }
}


/**
 * Read len bytes from pipe.
 *
 * @param[in] fd   envFd File descriptor to read env from.
 * @param[in] buf  buffer where the data is read into. The buf should be
 *                 of size len.
 * @param[in] len  length of the buffer.
 *
 * @return TRUE on successful execution, FALSE otherwise.
 */

static gboolean
ToolsReadEnv(int fd,
              void *buf,
              size_t len)
{
   char *ptr;
   ssize_t bytesRead;

   if (buf == NULL) {
      return FALSE;
   }

   ptr = buf;
   while (len > 0) {
      bytesRead = read(fd, ptr, len);
      if (bytesRead == -1) {
         if (errno == EINTR) {
            continue;
         }
         return FALSE;
      }

      if (bytesRead == 0) {
         return FALSE;
      }

      len -= bytesRead;
      ptr += bytesRead;
   }

   return TRUE;
}


/**
 * Tools function to set up environment from parent process.
 *
 * @param[in] fd   envFd File descriptor to read env from.
 *
 * @return TRUE on successful execution, FALSE otherwise.
 */

static gboolean
ToolsSetupEnv(int fd)
{
   size_t envSize;
   long argMax;
   char *envBuf = NULL;
   gboolean ret = FALSE;
   gchar *ptr;
   gchar *end;

   ASSERT(fd != -1);

   /* Get the env size. */
   if (!ToolsReadEnv(fd, &envSize, sizeof(envSize))) {
      g_printerr("Failed to get information of environment file. "
                 "fd:%d, error:%s", fd, strerror(errno));
      goto exit;
   }

   /* User can have empty environment. */
   if (envSize == 0) {
      return TRUE;
   }

   argMax = sysconf(_SC_ARG_MAX);
   if (argMax < 0) {
      g_printerr("Failed to get _SC_ARG_MAX information. error:%s",
                  strerror(errno));
      goto exit;
   }

   /*
    * _SC_ARG_MAX is upper bound for env and args together. Before the change
    * to pass * env through pipes, envp was passed. That environment size
    * couldn't cross _SC_ARG_MAX.
    * The number of args is very small, so will just check envSize against
    * _SC_ARG_MAX.
    */
   if (envSize > (size_t)argMax) {
      g_printerr("Environment size exceeds maxinum. envSize: %zu argMax: %ld\n",
                  envSize, argMax);
      goto exit;
   }

   /* Read env from envFd. */
   envBuf = g_malloc(envSize);
   if (!ToolsReadEnv(fd, envBuf, envSize)) {
      g_printerr("Could not read environment from envFd: %s",
                  strerror(errno));
      goto exit;
   }
   ptr = envBuf;
   end = envBuf + envSize;

   while (ptr < end) {
      char *nullPtr;
      size_t maxLen;
      char *eqSign;

      maxLen = end - ptr;
      nullPtr = memchr(ptr, '\0', maxLen);
      if (nullPtr == NULL) {
         /* No null terminator. */
         g_printerr("Could not find null terminator.");
         goto exit;
      }

      eqSign = memchr(ptr, '=', nullPtr - ptr);
      if (eqSign) {
         *eqSign = '\0';
         if (setenv(ptr, eqSign + 1, 1) < 0) {
            g_printerr("Could not set environment from envFd. Error: :%s",
                        strerror(errno));
            goto exit;
         }
      }

      /* Step over to next entry */
      ptr = nullPtr + 1;
   }

   ret = TRUE;

exit:
   g_free(envBuf);
   return ret;
}


/**
 * Tools daemon entry function.
 *
 * @param[in] argc   Argument count.
 * @param[in] argv   Argument array.
 * @param[in] envp   User environment.
 *
 * @return 0 on successful execution, error code otherwise.
 */

int
main(int argc,
     char *argv[],
     const char *envp[])
{
   int i;
   int ret = EXIT_FAILURE;
   char **argvCopy;
   GSource *src;

   /*
    * Check that environment is a VM
    */
   if (!VmCheck_IsVirtualWorld()) {
      goto exit;
   }

   Unicode_Init(argc, &argv, NULL);

   /*
    * ToolsCore_ParseCommandLine() uses g_option_context_parse(), which modifies
    * argv. We don't want that to happen, so we make a copy of the array and
    * use that as the argument instead.
    */
   argvCopy = g_malloc(argc * sizeof *argvCopy);
   for (i = 0; i < argc; i++) {
      argvCopy[i] = argv[i];
   }

   setlocale(LC_ALL, "");

   i = atexit(VMTools_TeardownVmxGuestLog);
   ASSERT(i == 0);
   VMTools_UseVmxGuestLog(VMTOOLS_APP_NAME);

   /*
    * ConfigLogging will be reset due to the config file being loaded.
    * Set to vmtoolsd, temporarily, then clear.
    * This is performed early to update env settings from the config file.
    */
   gState.name = G_LOG_DOMAIN;
   ToolsCore_ReloadConfig(&gState, TRUE);
   gState.name = NULL;

   VMTools_BindTextDomain(VMW_TEXT_DOMAIN, NULL, NULL);

   if (!ToolsCore_ParseCommandLine(&gState, argc, argvCopy)) {
      g_free(argvCopy);
      goto exit;
   }
   g_free(argvCopy);
   argvCopy = NULL;

   /*
    * Drops privilege to the real uid and gid of the process
    * for the "vmusr" service.
    */
   if (TOOLS_IS_USER_SERVICE(&gState)) {
      uid_t uid = getuid();
      gid_t gid = getgid();

      if ((Id_SetREGid(gid, gid) != 0) ||
          (Id_SetREUid(uid, uid) != 0)) {
         g_printerr("could not drop privileges: %s", strerror(errno));
         ToolsCloseFds();
         goto exit;
      }

      if (!ToolsSetCloexecFlag(gState.ctx.blockFD) ||
          !ToolsSetCloexecFlag(gState.ctx.uinputFD) ||
          !ToolsSetCloexecFlag(gState.ctx.envFD)) {
         ToolsCloseFds();
         goto exit;
      }

      if (!ToolsSetupEnv(gState.ctx.envFD)) {
         ToolsCloseFds();
         goto exit;
      }

      close(gState.ctx.envFD);
      gState.ctx.envFD = -1;
   }

   VMTools_SetupEnv(G_LOG_DOMAIN, gState.ctx.config, TRUE);

   if (gState.pidFile != NULL) {
      /*
       * If argv[0] is not an absolute path, make it so; all other path
       * arguments should have been given as absolute paths if '--background'
       * was used, or things may not work as expected.
       */
      if (!g_path_is_absolute(argv[0])) {
         gchar *abs = g_find_program_in_path(argv[0]);
         if (abs == NULL || strcmp(abs, argv[0]) == 0) {
            char *cwd = File_Cwd(NULL);
            g_free(abs);
            abs = g_strdup_printf("%s%c%s", cwd, DIRSEPC, argv[0]);
            vm_free(cwd);
         }
         argv[0] = abs;
      }

      /*
       * Need to remove --background from the command line or we'll get
       * into an infinite loop. ToolsCore_ParseCommandLine() already
       * validated that "-b" has an argument, so it's safe to assume the
       * data is there.
       */
      for (i = 1; i < argc; i++) {
         size_t count = 0;
         if (strcmp(argv[i], "--background") == 0 ||
             strcmp(argv[i], "-b") == 0) {
            count = 2;
         } else if (g_str_has_prefix(argv[i], "--background=")) {
            count = 1;
         }
         if (count) {
            memmove(argv + i, argv + i + count, (argc - i - count) * sizeof *argv);
            argv[argc - count] = NULL;
            break;
         }
      }

      if (!Hostinfo_Daemonize(argv[0],
                              argv,
                              HOSTINFO_DAEMONIZE_LOCKPID,
                              gState.pidFile, NULL, 0)) {
         goto exit;
      }
      return 0;
   }

   ToolsCore_Setup(&gState);

   src = VMTools_NewSignalSource(SIGHUP);
   VMTOOLSAPP_ATTACH_SOURCE(&gState.ctx, src,
                            ToolsCoreSigHUPCb, &gState, NULL);
   g_source_unref(src);

   src = VMTools_NewSignalSource(SIGINT);
   VMTOOLSAPP_ATTACH_SOURCE(&gState.ctx, src,
                            ToolsCoreSigHandler, gState.ctx.mainLoop, NULL);
   g_source_unref(src);

   src = VMTools_NewSignalSource(SIGQUIT);
   VMTOOLSAPP_ATTACH_SOURCE(&gState.ctx, src,
                            ToolsCoreSigHandler, gState.ctx.mainLoop, NULL);
   g_source_unref(src);

   /* On Mac OS, launchd uses SIGTERM. */
   src = VMTools_NewSignalSource(SIGTERM);
   VMTOOLSAPP_ATTACH_SOURCE(&gState.ctx, src,
                            ToolsCoreSigHandler, gState.ctx.mainLoop, NULL);
   g_source_unref(src);

   src = VMTools_NewSignalSource(SIGUSR1);
   VMTOOLSAPP_ATTACH_SOURCE(&gState.ctx, src, ToolsCoreSigUsrHandler, NULL, NULL);
   g_source_unref(src);

   /* Ignore SIGUSR2 by default. */
   signal(SIGUSR2, SIG_IGN);

   signal(SIGPIPE, SIG_IGN);

   /*
    * Save the original environment so that we can safely spawn other
    * applications (since we may have to modify the original environment
    * to launch vmtoolsd successfully).
    */
   gState.ctx.envp = System_GetNativeEnviron((const char **)environ);

   ToolsCoreWorkAroundLoop(&gState, TRUE);
   ret = ToolsCore_Run(&gState);
   ToolsCoreWorkAroundLoop(&gState, FALSE);

   if (gState.pidFile != NULL) {
      g_unlink(gState.pidFile);
   }
exit:
   return ret;
}
