/* Settings file location and import of the original UZ7HO ini files.
 * Part of SoundModem Port, GPL-3.0-or-later.
 *
 * SoundModem 1.14 and HS SoundModem 0.27 use the same section and key
 * names as this program (QtSoundModem is a port of SoundModem), so most
 * keys are copied as they are. The differences handled here:
 *  - ModemType: SoundModem 1.14 numbers 0-14 are the same here; HS
 *    SoundModem has its own numbering, mapped through hs_modes.c.
 *  - DualChan (channel B on/off) becomes soundChannel1/2 (left/right).
 *  - PTT=NONE becomes "None".
 *  - Sound device numbers, sample rates and window/font layout are not
 *    copied: devices are chosen by name and the rate follows the modes.
 */
#include <QFileInfo>
#include <QSettings>
#include <QStringList>
#include "smp_settings.h"
#include "UZ7HOStuff.h"
#include "hs_modes.h"

extern "C" char modes_name[modes_count][MODE_NAME_LEN];

QString smpConfigFile = QStringLiteral("QtSoundModem.ini");

static QString valueString(const QVariant &v)
{
	// QSettings splits values containing commas into a list
	if (v.type() == QVariant::StringList)
		return v.toStringList().join(QStringLiteral(","));
	return v.toString();
}

bool smpImportIni(const QString &source, QString *report)
{
	QStringList notes;

	if (!QFileInfo(source).isReadable())
	{
		if (report)
			*report = QStringLiteral("Cannot read %1").arg(source);
		return false;
	}

	QSettings in(source, QSettings::IniFormat);
	QSettings out(smpConfigFile, QSettings::IniFormat);
	const QStringList groups = in.childGroups();
	const bool hs = groups.contains(QStringLiteral("Mobitex")) ||
		in.contains(QStringLiteral("AX25_A/FullDuplex")) ||
		QFileInfo(source).fileName().startsWith(QStringLiteral("hs_"), Qt::CaseInsensitive);
	int copied = 0;

	notes << QStringLiteral("Importing %1 (%2)").arg(source,
		hs ? QStringLiteral("HS SoundModem") : QStringLiteral("SoundModem"));

	// Sections copied key by key
	static const char *const sections[] = { "AX25_A", "AX25_B", "AGWHost", "KISS", "Mobitex" };

	for (const char *sec : sections)
	{
		in.beginGroup(QLatin1String(sec));
		const QStringList keys = in.childKeys();
		for (const QString &k : keys)
		{
			out.setValue(QStringLiteral("%1/%2").arg(QLatin1String(sec), k), valueString(in.value(k)));
			copied++;
		}
		in.endGroup();
	}

	// [Init]: everything except device numbers, sample rates and buffers
	static const char *const initSkip[] = { "SndRXDevice", "SndTXDevice", "RXSampleRate", "TXSampleRate",
		"RX_corr_PPM", "TX_corr_PPM", "TXBufNumber", "RXBufNumber", "Priority", "DualChan" };

	in.beginGroup(QStringLiteral("Init"));
	const QStringList initKeys = in.childKeys();
	for (const QString &k : initKeys)
	{
		bool skip = false;
		for (const char *s : initSkip)
			if (k == QLatin1String(s))
				skip = true;
		if (skip)
			continue;

		QString v = valueString(in.value(k));
		if (k == QLatin1String("PTT") && v.compare(QLatin1String("NONE"), Qt::CaseInsensitive) == 0)
			v = QStringLiteral("None");
		out.setValue(QStringLiteral("Init/") + k, v);
		copied++;
	}
	const bool dual = in.value(QStringLiteral("DualChan"), 0).toInt() != 0;
	in.endGroup();

	out.setValue(QStringLiteral("Modem/soundChannel1"), 1);					// left
	out.setValue(QStringLiteral("Modem/soundChannel2"), dual ? 2 : 0);		// right or off
	notes << QStringLiteral("Channel A on the left; channel B %1").arg(dual ? QStringLiteral("on the right") : QStringLiteral("off"));

	// [Modem]
	in.beginGroup(QStringLiteral("Modem"));
	const QStringList modemKeys = in.childKeys();
	for (const QString &k : modemKeys)
	{
		if (k.startsWith(QLatin1String("ModemType")))
		{
			const int ch = k.mid(9).toInt();
			const int orig = in.value(k).toInt();
			int speed = hs ? hs_speed_from_hs_index(orig) : (orig >= 0 && orig <= 14 ? orig : -1);

			if (speed < 0)
			{
				notes << QStringLiteral("Channel %1: modem type %2 not recognised, left unchanged")
					.arg(QChar('A' + ch - 1)).arg(orig);
				continue;
			}
			out.setValue(QStringLiteral("Modem/") + k, speed);
			copied++;
			if (ch >= 1 && ch <= 4 && speed < modes_count)
				notes << QStringLiteral("Channel %1: %2").arg(QChar('A' + ch - 1)).arg(QLatin1String(modes_name[speed]));
			continue;
		}
		out.setValue(QStringLiteral("Modem/") + k, valueString(in.value(k)));
		copied++;
	}
	in.endGroup();

	out.sync();
	notes << QStringLiteral("%1 settings copied into %2").arg(copied).arg(smpConfigFile);
	notes << QStringLiteral("Sound devices keep the names from the original; check them in Setup Devices.");

	if (report)
		*report = notes.join(QStringLiteral("\n"));
	return out.status() == QSettings::NoError;
}
