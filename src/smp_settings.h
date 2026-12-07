/* Settings file location and import of the original UZ7HO ini files.
 * Part of SoundModem Port, GPL-3.0-or-later.
 */
#ifndef SMP_SETTINGS_H
#define SMP_SETTINGS_H

#include <QString>

/* The ini file used for all settings ("QtSoundModem.ini" in the working
 * directory unless --config is given). */
extern QString smpConfigFile;

/* Copy the settings of an original soundmodem.ini (SoundModem 1.14) or
 * hs_soundmodem.ini (HS SoundModem 0.27) into smpConfigFile. The file
 * type is detected from its contents. Returns false if the file cannot be
 * read; report gets a human-readable summary either way. */
bool smpImportIni(const QString &source, QString *report);

#endif
