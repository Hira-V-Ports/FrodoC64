// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// sys.cpp -- Hira-V's files for the Frodo core's C library (hirav/compat.cpp)
// (Hira-V; not part of Frodo). The core is hosted C++, built against newlib's
// headers, and cannot include libu (whose headers need the freestanding
// <cstdlib>); this unit is built freestanding, as the app is, and gives
// compat.cpp the calls it needs as plain C.
#include "libu.hpp"

using namespace u;

extern "C" {

int hirav_sys_open(const char * path, unsigned flags) { return open(ustr(path), flags); }
int hirav_sys_read(int fd, void * buf, unsigned n) { return read(fd, buf, n); }
int hirav_sys_write(int fd, const void * buf, unsigned n) { return write(fd, buf, n); }
long long hirav_sys_lseek(int fd, long long off, unsigned whence) { return lseek(fd, off, whence); }
int hirav_sys_close(int fd) { return close(fd); }
int hirav_sys_unlink(const char * path) { return unlink(ustr(path)); }

[[noreturn]] void hirav_sys_exit(int code) { exit(code); }

// 1 a directory, 0 a file, negative if there is nothing there.
int hirav_sys_kind(const char * path)
{
    usys::Stat st{};
    const i32 r = stat(ustr(path), &st);
    if (r < 0) return r;
    return (st.attr & usys::ATTR_DIR) ? 1 : 0;
}

// The open flags, by their usys names, for compat.cpp (which cannot see them).
// extern: a namespace-scope const is otherwise internal to this unit.
extern const unsigned hirav_sys_rdonly, hirav_sys_wronly, hirav_sys_rdwr, hirav_sys_creat, hirav_sys_trunc;
const unsigned hirav_sys_rdonly = usys::OPEN_RDONLY, hirav_sys_wronly = usys::OPEN_WRONLY,
               hirav_sys_rdwr = usys::OPEN_RDWR, hirav_sys_creat = usys::OPEN_CREAT,
               hirav_sys_trunc = usys::OPEN_TRUNC;

}  // extern "C"
