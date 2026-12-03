#pragma once

#include <functional>
#include <string>

namespace karaoke::util {

// Log dell'app: ogni riga va al debugger (OutputDebugString), al file scelto e alla funzione
// impostata (es. la console). Si può chiamare da qualsiasi thread, ma non dal thread audio nel
// percorso di ogni blocco (prende un mutex e scrive su file).
void log(const std::string& message);

// File di log (UTF-8, in aggiunta). Vuoto = nessun file.
void setLogFile(const std::wstring& path);

// Funzione chiamata per ogni riga, con l'orario già davanti. nullptr = nessuna.
void setLogSink(std::function<void(const std::string&)> sink);

// Da UTF-16 (API di Windows) a UTF-8.
std::string toUtf8(const std::wstring& s);
// Da UTF-8 a UTF-16.
std::wstring fromUtf8(const std::string& s);

}  // namespace karaoke::util
