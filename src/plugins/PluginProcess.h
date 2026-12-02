#pragma once

#include <Kode/Sdk/Process.h>

#include <QStringList>

#include <memory>

namespace kode
{

namespace lsp
{
class LanguageServers;
} // namespace lsp

// What runs a plugin's Process (sdk::Host::startProcess()): a QProcess for a
// file:// folder (or none), its program found in `searchPath`; a
// RemoteProcess on the host of an ssh:// one. Null: it failed, `process` told so.
[[nodiscard]] std::unique_ptr<sdk::ProcessRun> startPluginProcess(sdk::Process &process, const QStringList &searchPath);
// The same in `servers`' search path, once it knows the login shell's PATH:
// a plugin activated as Kode opens runs its programs before that.
[[nodiscard]] std::unique_ptr<sdk::ProcessRun>
startPluginProcess(sdk::Process &process, const lsp::LanguageServers &servers);

} // namespace kode
