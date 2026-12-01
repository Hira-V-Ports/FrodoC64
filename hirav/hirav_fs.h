// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// hirav_fs.h -- the std::filesystem calls Frodo's core makes, on Hira-V's files
// (Hira-V; not part of Frodo). Each vendored file that used std::filesystem
// says "namespace fs = hirav_fs;" instead (marked Hira-V: there).
#pragma once
#include <string>

namespace hirav_fs {
bool is_directory(const std::string & path);
bool is_regular_file(const std::string & path);
bool remove(const std::string & path);
}
