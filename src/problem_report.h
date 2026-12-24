#pragma once

#include <string>

// System > Report a Problem: the logs of this run and the one before, and the watchdog's
// notes, in one file to attach to a bug report. Nothing is sent anywhere.
namespace rg::problemreport
{

// Writes it and returns where, or nothing when it could not.
std::string write();

} // namespace rg::problemreport
