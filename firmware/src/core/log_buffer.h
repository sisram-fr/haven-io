// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
#ifndef LOG_BUFFER_H
#define LOG_BUFFER_H
#include <Arduino.h>
#include <vector>

void addLogMessage(const String &msg);
std::vector<String> getLogMessages();

#endif // LOG_BUFFER_H
