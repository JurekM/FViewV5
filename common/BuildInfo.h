// BuildInfo.h
// Accessors for the build stamp generated into BuildInfo.cpp by cmake/MakeBuildInfo.cmake
// on every build: project version, local build number, git commit (with -dirty for
// uncommitted changes), build time, and whether this is an official release. See the
// script header for the contract.

#pragma once

namespace fview
{

[[nodiscard]] const char* buildVersion();    // "5.0.0"
[[nodiscard]] int         buildNumber();     // local build ordinal; 0 in an official build
[[nodiscard]] const char* buildCommit();     // "a548a05" / "a548a05-dirty" / "no-git"
[[nodiscard]] const char* buildTimestamp();  // "2026-07-18 22:01:33"

/// What --version and About show. An official release: just the version, "5.0.0". Any other
/// build: "5.0.0 dev-123 a548a05-dirty 2026-07-18 22:01:33", which tells local builds apart.
[[nodiscard]] const char* buildDescription();

/// Built with FVIEW_OFFICIAL_BUILD: a published release, from a committed tree.
[[nodiscard]] bool isOfficialBuild();

}  // namespace fview
