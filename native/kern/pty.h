// Pseudo terminals: /dev/ptmx clones a master, /dev/ttysNNN is its slave (xnu bsd/kern/tty_ptmx.c), and
// /dev/tty is the caller's controlling terminal. MobileTerminal's forkpty() needs them.
#pragma once
#include <sys/stat.h>
#include <cstdint>
#include <string>
#include <vector>

#include "kern/kernel.h"

namespace kern::pty {

// sys_open: true when the path is a pty node (r = fd or error).
bool open_hook(Kernel& k, const std::string& guest_path, int flags, Ret& r);
// sys_write / sys_writev on a pty end: line discipline on the way in (master) or out (slave).
bool write_hook(Kernel& k, HostFile& f, const void* buf, size_t n, Ret& r);
// sys_ioctl: termios, window size, process group, controlling tty, grantpt / ptsname / unlockpt.
bool ioctl_hook(Kernel& k, HostFile& f, uint32_t cmd, uint32_t arg, Ret& r);
// fstat: a character device, as on the device.
bool fstat_hook(HostFile& f, struct stat& s);
// Names to list in /dev: "ptmx" and every live "ttysNNN".
std::vector<std::string> dev_names();
// stat / lstat of /dev/ptmx or a live /dev/ttysNNN (grantpt and ttyname stat them).
bool stat_hook(Kernel& k, const std::string& guest_path, struct stat& s);
// chmod / chown (path or fd) of /dev/ptmx or a live /dev/ttysNNN: sshd and login give the slave to the user who
// logs in. Kept on the pty for stat; mode -1 and uid/gid 0xffffffff keep the value. false: not a pty.
bool set_attr_hook(Kernel& k, const std::string& guest_path, int mode, uint32_t uid, uint32_t gid);
bool fset_attr_hook(HostFile& f, int mode, uint32_t uid, uint32_t gid);
// SCM_RIGHTS: a pty fd sent to another process (sshd's monitor hands the pty to the session) stays a pty there.
void note_send(const HostFile& f);
void note_recv(HostFile& f);

}  // namespace kern::pty
