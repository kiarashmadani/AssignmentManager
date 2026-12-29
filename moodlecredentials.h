#ifndef MOODLECREDENTIALS_H
#define MOODLECREDENTIALS_H

#include <QByteArray>

namespace MoodleCredentials {
QByteArray read();
bool write(const QByteArray &session);
bool clear();
}

#endif
