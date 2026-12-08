// GUI test: starts the real SoundModem window (the app's own main()), then
// clicks through menus, dialogs and controls the way a user would and checks
// that each action changes the modem state and the settings file as it
// should, without crashes, hangs or stray dialogs.
//
// Sound goes over UDP to 127.0.0.1 on free ports (Init/SoundMode=3), so no
// sound card is opened and nothing is transmitted on a radio. The AGW and
// KISS servers listen on free ports, so this can run beside another
// SoundModem. Each run uses a fresh settings file in a temporary directory.
//
// Runs offscreen by default. To watch it click around on your desktop:
//     SMP_GUI_TEST_VISIBLE=1 ./test_gui
// Normal QtTest options work after the program name (-v2, test names, ...).
//
// Part of SoundModem Port, GPL-3.0-or-later.

#include <QtTest>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QDialog>
#include <QFileDialog>
#include <QFontDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextEdit>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

#include "QtSoundModem.h"
#include "UZ7HOStuff.h"
#include "hs_modes.h"
#include "smp_settings.h"

int smp_app_main(int argc, char *argv[]);

extern QtSoundModem *w;
extern workerThread *t;
extern int Closing;
extern int MintoTray;
extern int WaterfallMax;
extern int SoundMode;
extern int txLatency;
extern "C" char modes_name[modes_count][MODE_NAME_LEN];
extern "C" char CWIDMark[32];
extern "C" char CWIDCall[128];
extern "C" int Firstwaterfall;
extern "C" int Secondwaterfall;

// ---------------------------------------------------------------------------
// Scratch environment

static QTemporaryDir *scratch;
static QString iniPath;
static int agwPort, kissPort, udpRxPort, udpTxPort;

static int freePort()
{
	QTcpServer s;
	s.listen(QHostAddress::LocalHost, 0);
	return s.serverPort();
}

// Read a key straight from the file on disk (not through QSettings' cache),
// so a check passes only if the app really wrote it out.
static QString iniOnDisk(const QString &section, const QString &key)
{
	QFile f(iniPath);
	if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
		return QString();

	QString cur;
	while (!f.atEnd())
	{
		QString line = QString::fromUtf8(f.readLine()).trimmed();
		if (line.startsWith('[') && line.endsWith(']'))
			cur = line.mid(1, line.size() - 2);
		else if (cur == section && line.startsWith(key + "="))
			return line.mid(key.size() + 1);
	}
	return QString();
}

// ---------------------------------------------------------------------------
// Modal dialogs
//
// Every dialog in the app runs QDialog::exec(), which blocks the click that
// opened it. So a handler is queued first, the click is made, and the handler
// runs on the dialog from inside its own event loop. Any dialog nobody asked
// for (an error box, a debug "You Clicked ..." box) is recorded and closed
// so the test reports it instead of hanging.

using Handler = std::function<void(QWidget *)>;

static QString describe(QWidget *m)
{
	QString d = QString("%1 \"%2\"").arg(m->metaObject()->className(), m->windowTitle());
	if (QMessageBox *mb = qobject_cast<QMessageBox *>(m))
		d += ": " + mb->text().simplified();
	return d;
}

static void forceClose(QWidget *m)
{
	if (QDialog *d = qobject_cast<QDialog *>(m))
		d->reject();
	else
		m->close();
}

class ModalDriver : public QObject
{
public:
	struct Expect { QString what; Handler fn; bool *ran; };

	QList<Expect> queue;
	QStringList unexpected;
	QList<QPointer<QWidget>> seen;
	QTimer poller;

	ModalDriver()
	{
		poller.setInterval(20);
		connect(&poller, &QTimer::timeout, this, &ModalDriver::poll);
		poller.start();
	}

	void poll()
	{
		QWidget *m = QApplication::activeModalWidget();

		if (!m || !m->isVisible())
			return;

		for (const QPointer<QWidget> &p : seen)
			if (p == m)
				return;

		seen.removeAll(nullptr);
		seen.append(m);

		QPointer<QWidget> guard(m);

		if (queue.isEmpty())
		{
			unexpected << describe(m);
			QTimer::singleShot(0, [guard] { if (guard) forceClose(guard); });
			return;
		}

		Expect e = queue.takeFirst();

		// Run the handler from a fresh single-shot timer: this poll timer must
		// stay free to notice dialogs that the handler opens in turn.
		QTimer::singleShot(0, [e, guard] {
			if (!guard)
				return;
			*e.ran = true;
			e.fn(guard);
			if (guard && guard->isVisible())
			{
				// Handler failed part-way or left it open; don't hang the app.
				if (!QTest::currentTestFailed())
					QTest::qFail(qPrintable("handler left dialog open: " + describe(guard)), __FILE__, __LINE__);
				forceClose(guard);
			}
		});
	}
};

static ModalDriver *modals;

struct Step { QString what; Handler fn; };

// Queue handlers for the next dialogs (in the order they will open), do
// `trigger`, and check that every one of them appeared. A dialog that opens
// only after an earlier one has closed must be queued here too, since the
// earlier handler cannot wait for it.
static bool withDialogs(std::function<void()> trigger, const QList<Step> &steps, int timeoutMs = 5000)
{
	QVector<bool> ran(steps.size(), false);	// sized once: handlers hold pointers into it
	for (int i = 0; i < steps.size(); i++)
		modals->queue.append({ steps[i].what, steps[i].fn, &ran[i] });
	trigger();

	QElapsedTimer tm;
	tm.start();
	while (ran.contains(false) && tm.elapsed() < timeoutMs)
		QTest::qWait(20);

	bool ok = true;
	for (int i = 0; i < steps.size(); i++)
	{
		if (ran[i])
			continue;
		for (int j = 0; j < modals->queue.size(); j++)
			if (modals->queue[j].ran == &ran[i])
				modals->queue.removeAt(j--);
		if (ok && !QTest::currentTestFailed())
			QTest::qFail(qPrintable("expected dialog did not open: " + steps[i].what), __FILE__, __LINE__);
		ok = false;
	}
	return ok;
}

static bool withDialog(const QString &what, std::function<void()> trigger, Handler fn, int timeoutMs = 5000)
{
	return withDialogs(trigger, { { what, fn } }, timeoutMs);
}

// Click a QMessageBox button by its standard role.
static void clickBox(QWidget *m, QMessageBox::StandardButton b)
{
	QMessageBox *mb = qobject_cast<QMessageBox *>(m);
	QVERIFY2(mb, qPrintable("not a message box: " + describe(m)));
	QAbstractButton *btn = mb->button(b);
	QVERIFY2(btn, qPrintable("message box has no such button: " + describe(m)));
	QTest::mouseClick(btn, Qt::LeftButton);
}

template <class T> static T *child(QWidget *parent, const char *name)
{
	T *c = parent->findChild<T *>(name);
	if (!c)
		qWarning("no child %s named %s", T::staticMetaObject.className(), name);
	return c;
}

static void setText(QLineEdit *e, const QString &text)
{
	e->setFocus();
	e->selectAll();
	QTest::keyClick(e, Qt::Key_Backspace);
	QTest::keyClicks(e, text);
}

// Click a top-level menu bar entry (and an item in its drop-down menu).
static void clickMenu(const QString &top, const QString &item = QString())
{
	QMenuBar *bar = w->menuBar();
	QAction *topAct = nullptr;

	for (QAction *a : bar->actions())
		if (a->text().remove('&') == top)
			topAct = a;

	QVERIFY2(topAct, qPrintable("no menu " + top));
	QTest::mouseClick(bar, Qt::LeftButton, {}, bar->actionGeometry(topAct).center());

	if (item.isEmpty())
		return;

	QMenu *menu = topAct->menu();
	QVERIFY2(menu, qPrintable(top + " is not a menu"));
	QTRY_VERIFY(menu->isVisible());

	QAction *act = nullptr;
	for (QAction *a : menu->actions())
		if (a->text().remove('&') == item)
			act = a;

	QVERIFY2(act, qPrintable("no item " + item + " in " + top));
	QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(act).center());
}

// ---------------------------------------------------------------------------

class GuiTest : public QObject
{
	Q_OBJECT

	QComboBox *mode(char ch) { return w->findChild<QComboBox *>(QString("mode%1").arg(ch)); }

	void openModems(Handler fn) { withDialog("Setup Modems", [] { clickMenu("Settings", "Setup Modems"); }, fn); }
	void openDevices(Handler fn) { withDialog("Setup Devices", [] { clickMenu("Settings", "Setup Devices"); }, fn); }

	void clickButton(QWidget *dlg, const char *name)
	{
		QPushButton *b = child<QPushButton>(dlg, name);
		QVERIFY(b);
		QTest::mouseClick(b, Qt::LeftButton);
	}

private slots:

	void init()
	{
		modals->unexpected.clear();
	}

	void cleanup()
	{
		QTest::qWait(50);
		QStringList stray = modals->unexpected;
		modals->unexpected.clear();
		modals->queue.clear();
		QVERIFY2(stray.isEmpty(), qPrintable("unexpected dialog(s): " + stray.join("; ")));
		if (QTest::currentTestFunction() != QLatin1String("closeWindowQuitsApp"))
			QVERIFY2(t->isRunning(), "modem worker thread stopped");
	}

	void startupState()
	{
		QTRY_VERIFY(w && w->isVisible());
		QVERIFY(t->isRunning());

		QString title = w->windowTitle();
		QVERIFY2(title.contains(QString("Ports %1*/%2*").arg(agwPort).arg(kissPort)), qPrintable(title));

		QCOMPARE(mode('A')->count(), modes_count);
		auto *model = qobject_cast<QStandardItemModel *>(mode('A')->model());
		QVERIFY(model);
		for (int i = 0; i < modes_count; i++)
		{
			bool placeholder = QString(modes_name[i]) == "Not Available";
			QVERIFY2(model->item(i)->isEnabled() == (hs_speed_available(i) && !placeholder),
				qPrintable(QString("mode %1 \"%2\" enabled=%3").arg(i).arg(modes_name[i]).arg(model->item(i)->isEnabled())));
		}

		QCOMPARE(mode('A')->currentIndex(), speed[0]);
	}

	void serversAcceptConnections()
	{
		for (int port : { agwPort, kissPort })
		{
			QTcpSocket s;
			s.connectToHost(QHostAddress::LocalHost, port);
			QVERIFY2(s.waitForConnected(2000), qPrintable(QString("port %1: %2").arg(port).arg(s.errorString())));
			s.disconnectFromHost();
		}
	}

	void aboutBox()
	{
		withDialog("About", [] { clickMenu("About"); }, [](QWidget *m) {
			QVERIFY2(describe(m).contains("UZ7HO"), qPrintable(describe(m)));
			clickBox(m, QMessageBox::Ok);
		});
	}

	void viewMenuTogglesWaterfalls()
	{
		int before = Firstwaterfall;

		clickMenu("View", "First waterfall");
		QTRY_COMPARE(Firstwaterfall, !before);
		QTRY_COMPARE(iniOnDisk("Window", "Waterfall1").toInt(), int(!before));

		clickMenu("View", "Second Waterfall");
		clickMenu("View", "Second Waterfall");
		clickMenu("View", "First waterfall");
		QTRY_COMPARE(Firstwaterfall, before);
		QTest::qWait(200);			// let the waterfall thread draw a few lines
	}

	void restartWaterfall()
	{
		clickMenu("Restart Waterfall");
		QTest::qWait(200);
	}

	// Pick every selectable mode on channel A and B while the modem runs.
	void everyModeSelectable_data()
	{
		QTest::addColumn<char>("ch");
		QTest::newRow("A") << 'A';
		QTest::newRow("B") << 'B';
	}

	void everyModeSelectable()
	{
		QFETCH(char, ch);
		int chan = ch - 'A';
		QComboBox *box = mode(ch);
		int original = box->currentIndex();
		QStringList failures;

		for (int i = 0; i < modes_count; i++)
		{
			auto *model = qobject_cast<QStandardItemModel *>(box->model());
			if (!model->item(i)->isEnabled() || i == box->currentIndex())
				continue;

			box->setCurrentIndex(i);

			QTest::qWait(60);		// run the demodulator in this mode for a moment

			if (speed[chan] != i)
				failures << QString("%1: speed=%2").arg(modes_name[i]).arg(speed[chan]);
			if (iniOnDisk("Modem", QString("ModemType%1").arg(chan + 1)).toInt() != i)
				failures << QString("%1: not saved").arg(modes_name[i]);
		}

		box->setCurrentIndex(original);
		QTest::qWait(100);
		QVERIFY2(failures.isEmpty(), qPrintable(failures.join("; ")));
	}

	void modeChosenWithMouse()
	{
		QComboBox *box = mode('A');
		int target = box->findText(modes_name[SPEED_300]);
		QVERIFY(target >= 0);

		QTest::mouseClick(box, Qt::LeftButton);
		QAbstractItemView *view = box->view();
		QTRY_VERIFY(view->isVisible());
		QModelIndex idx = view->model()->index(target, 0);
		view->scrollTo(idx);
		QTest::qWait(QApplication::doubleClickInterval() + 100);	// popup ignores an instant release
		QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(idx).center());

		QTRY_COMPARE(box->currentIndex(), target);
		QCOMPARE(speed[0], target);

		box->setCurrentIndex(SPEED_1200);
		QTRY_COMPARE(speed[0], int(SPEED_1200));
	}

	void centreFrequencyTyped()
	{
		QSpinBox *spin = w->findChild<QSpinBox *>("centerA");
		QVERIFY(spin);

		spin->setFocus();
		spin->selectAll();
		QTest::keyClicks(spin, "1500");
		QTest::keyClick(spin, Qt::Key_Enter);

		QTRY_COMPARE(int(rx_freq[0]), 1500);
		QTRY_COMPARE(iniOnDisk("Modem", "RXFreq1").toInt(), 1500);

		// Arrow keys step it too.
		int v = spin->value();
		QTest::keyClick(spin, Qt::Key_Up);
		QTRY_COMPARE(int(rx_freq[0]), spin->value());
		QVERIFY(spin->value() != v);
	}

	// Moving the DCD slider by keyboard, wheel or clicking the track must
	// change the threshold, not only dragging the handle.
	void dcdSliderKeyboard()
	{
		QSlider *s = w->findChild<QSlider *>("DCDSlider");
		QVERIFY(s);
		s->setFocus();
		QTest::keyClick(s, Qt::Key_PageUp);
		QTest::keyClick(s, Qt::Key_Right);
		QTest::qWait(50);
		QCOMPARE(dcd_threshold, s->value());
	}

	void rxOffsetSlider()
	{
		QSlider *s = w->findChild<QSlider *>("RXOffset");
		QVERIFY(s);
		s->setFocus();
		QTest::keyClick(s, Qt::Key_PageUp);
		QTRY_COMPARE(rxOffset, s->value());
		QCOMPARE(w->findChild<QLabel *>("RXOffsetLabel")->text(), QString("RX Offset %1").arg(rxOffset));
		QTRY_COMPARE(iniOnDisk("Modem", "rxOffset").toInt(), rxOffset);

		s->setValue(0);
		QTRY_COMPARE(rxOffset, 0);
	}

	void channelOffsetEntered()
	{
		QLineEdit *e = w->findChild<QLineEdit *>("RXOffsetA");
		QVERIFY(e);
		setText(e, "120");
		QTest::keyClick(e, Qt::Key_Return);
		QTRY_COMPARE(chanOffset[0], 120);

		setText(e, "0");
		QTest::keyClick(e, Qt::Key_Return);
		QTRY_COMPARE(chanOffset[0], 0);
	}

	// ---- Settings > Setup Modems

	void modemDialogShowsCurrentSettings()
	{
		openModems([](QWidget *d) {
			const char *names[4][3] = {
				{ "BPFWidthA", "TXBPFWidthA", "LPFWidthA" }, { "BPFWidthB", "TXBPFWidthB", "LPFWidthB" },
				{ "BPFWidthC", "TXBPFWidthC", "LPFWidthC" }, { "BPFWidthD", "TXBPFWidthD", "LPFWidthD" } };
			QStringList wrong;

			for (int c = 0; c < 4; c++)
			{
				int want[3] = { bpf[c], txbpf[c], lpf[c] };
				for (int k = 0; k < 3; k++)
				{
					QLineEdit *e = child<QLineEdit>(d, names[c][k]);
					if (e && e->text().toInt() != want[k])
						wrong << QString("%1 shows %2, setting is %3").arg(names[c][k], e->text()).arg(want[k]);
				}
			}
			QCOMPARE(child<QLineEdit>(d, "TXDelayA")->text().toInt(), int(txdelay[0]));
			QCOMPARE(child<QLineEdit>(d, "MaxFrameA")->text().toInt(), maxframe[0]);
			QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("; ")));
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
	}

	void modemDialogFilterButtons_data()
	{
		QTest::addColumn<QString>("button");
		for (char c : { 'A', 'B', 'C', 'D' })
			for (const char *k : { "showBPF_", "showTXBPF_", "showLPF_" })
				QTest::newRow(qPrintable(QString(k) + c)) << QString(k) + c;
	}

	// Each "Show" button must open the filter response window.
	void modemDialogFilterButtons()
	{
		QFETCH(QString, button);

		openModems([button](QWidget *d) {
			QPushButton *b = d->findChild<QPushButton *>(button);
			QVERIFY2(b, qPrintable("no button " + button));

			QString got;
			bool opened = withDialog("filter window", [b] { QTest::mouseClick(b, Qt::LeftButton); },
				[&got](QWidget *f) { got = describe(f); forceClose(f); }, 2000);

			QTest::mouseClick(d->findChild<QPushButton *>("cancelButton"), Qt::LeftButton);
			QVERIFY(opened);
			QVERIFY2(!got.startsWith("QMessageBox"), qPrintable(button + " opened " + got));
		});
	}

	void modemDialogPreEmphasisAllDisablesLevel()
	{
		openModems([](QWidget *d) {
			for (char c : { 'A', 'B', 'C', 'D' })
			{
				QCheckBox *all = d->findChild<QCheckBox *>(QString("preEmphAll%1").arg(c));
				QComboBox *db = d->findChild<QComboBox *>(QString("preEmph%1").arg(c));
				QVERIFY(all && db);
				bool was = all->isChecked();
				QTest::mouseClick(all, Qt::LeftButton);
				QCOMPARE(db->isEnabled(), was);
				QTest::mouseClick(all, Qt::LeftButton);
				QCOMPARE(db->isEnabled(), !was);
			}
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
	}

	void modemDialogOkSavesValues()
	{
		openModems([](QWidget *d) {
			setText(child<QLineEdit>(d, "TXDelayA"), "400");
			setText(child<QLineEdit>(d, "MaxFrameA"), "9");		// out of range -> 3
			setText(child<QLineEdit>(d, "TXTailB"), "77");
			setText(child<QLineEdit>(d, "DigiCallsA"), "n0call-1");
			QTest::mouseClick(child<QCheckBox>(d, "fullDuplexB"), Qt::LeftButton);
			QTest::mouseClick(child<QPushButton>(d, "okButton"), Qt::LeftButton);
		});

		QCOMPARE(int(txdelay[0]), 400);
		QCOMPARE(maxframe[0], 3);
		QCOMPARE(int(txtail[1]), 77);
		QCOMPARE(QString(MyDigiCall[0]), QString("N0CALL-1"));
		QTRY_COMPARE(iniOnDisk("Modem", "TxDelay1").toInt(), 400);
		QTRY_COMPARE(iniOnDisk("Modem", "TxTail2").toInt(), 77);

		// Reopening shows what was saved.
		openModems([](QWidget *d) {
			QCOMPARE(child<QLineEdit>(d, "TXDelayA")->text(), QString("400"));
			QCOMPARE(child<QLineEdit>(d, "MaxFrameA")->text(), QString("3"));
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
	}

	void modemDialogSaveButtonKeepsDialogOpen()
	{
		openModems([](QWidget *d) {
			setText(child<QLineEdit>(d, "TXDelayA"), "300");
			QTest::mouseClick(child<QPushButton>(d, "modemSave"), Qt::LeftButton);
			QCOMPARE(int(txdelay[0]), 300);
			QVERIFY(d->isVisible());
			QTest::mouseClick(child<QPushButton>(d, "okButton"), Qt::LeftButton);
		});
		QCOMPARE(int(txdelay[0]), 300);
	}

	void modemDialogCancelDiscards()
	{
		int before = txdelay[0];
		openModems([](QWidget *d) {
			setText(child<QLineEdit>(d, "TXDelayA"), "999");
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
		QCOMPARE(int(txdelay[0]), before);
	}

	void modemDialogEscapeThenReopen()
	{
		openModems([](QWidget *d) { QTest::keyClick(d, Qt::Key_Escape); });
		openModems([](QWidget *d) { QTest::mouseClick(child<QPushButton>(d, "okButton"), Qt::LeftButton); });
	}

	void modemDialogSendRsid()
	{
		openModems([](QWidget *d) {
			QTest::mouseClick(child<QPushButton>(d, "SendRSID_1"), Qt::LeftButton);
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
		QTest::qWait(1500);			// RSID goes out over UDP
	}

	// Text boxes are copied into fixed-size C buffers with strcpy, so each
	// must be limited to fit (length + NUL).
	void modemDialogTextLimitsFitBuffers()
	{
		openModems([](QWidget *d) {
			struct { const char *name; int size; } fields[] = {
				{ "CWIDCall", int(sizeof(CWIDCall)) }, { "CWIDMark", int(sizeof(CWIDMark)) },
				{ "DigiCallsA", int(sizeof(MyDigiCall[0])) }, { "DigiCallsB", int(sizeof(MyDigiCall[1])) },
				{ "DigiCallsC", int(sizeof(MyDigiCall[2])) }, { "DigiCallsD", int(sizeof(MyDigiCall[3])) },
			};
			QStringList bad;
			for (auto &f : fields)
			{
				QLineEdit *e = child<QLineEdit>(d, f.name);
				if (e && e->maxLength() >= f.size)
					bad << QString("%1 accepts %2 chars into a %3-byte buffer").arg(f.name).arg(e->maxLength()).arg(f.size);
			}
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
			QVERIFY2(bad.isEmpty(), qPrintable(bad.join("; ")));
		});
	}

	// ---- Settings > Setup Devices

	void devicesDialogShowsCurrentSettings()
	{
		openDevices([](QWidget *d) {
			QCOMPARE(child<QLineEdit>(d, "AGWPort")->text().toInt(), agwPort);
			QCOMPARE(child<QLineEdit>(d, "KISSPort")->text().toInt(), kissPort);
			QVERIFY(child<QCheckBox>(d, "AGWEnabled")->isChecked());
			QVERIFY(child<QCheckBox>(d, "KISSEnabled")->isChecked());
			QVERIFY(child<QRadioButton>(d, "UDP")->isChecked());
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
	}

	void devicesDialogPttFieldsFollowPort()
	{
		openDevices([](QWidget *d) {
			QComboBox *ptt = child<QComboBox>(d, "PTTPort");
			auto shown = [d](const char *n) { QWidget *c = d->findChild<QWidget *>(n); return c && !c->isHidden(); };
			auto pick = [ptt](const char *text) {
				int i = ptt->findText(text);
				QVERIFY2(i >= 0, text);
				ptt->setCurrentIndex(i);
			};

			pick("HAMLIB");
			QVERIFY(shown("VIDPID") && shown("PTTOn"));
			QCOMPARE(child<QLabel>(d, "CM108Label")->text(), QString("rigctrld Port"));

			pick("FLRIG");
			QCOMPARE(child<QLabel>(d, "CM108Label")->text(), QString("FLRig Port"));

			pick("CM108");
			QVERIFY(shown("VIDPID") && !shown("PTTOn"));

			pick("GPIO");
			QVERIFY(shown("GPIOLeft"));
			QCheckBox *dual = child<QCheckBox>(d, "DualPTT");
			if (!dual->isChecked())
				QTest::mouseClick(dual, Qt::LeftButton);
			QVERIFY(shown("GPIORight"));

			pick("None");
			for (const char *n : { "VIDPID", "PTTOn", "GPIOLeft", "GPIORight", "CAT", "RTS" })
				QVERIFY2(!shown(n), n);

			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
	}

	void devicesDialogUdpSoundAndServerConflict()
	{
		openDevices([](QWidget *d) {
			QCheckBox *srv = child<QCheckBox>(d, "UDPEnabled");
			QTest::mouseClick(srv, Qt::LeftButton);
			QVERIFY(srv->isChecked());

			withDialog("UDP conflict", [d] { QTest::mouseClick(d->findChild<QPushButton *>("okButton"), Qt::LeftButton); },
				[](QWidget *m) {
					QVERIFY2(describe(m).contains("UDP"), qPrintable(describe(m)));
					clickBox(m, QMessageBox::Ok);
				});

			QVERIFY2(d->isVisible(), "dialog closed despite the conflict");
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
		QVERIFY(!UDPServ);
	}

	void devicesDialogSoundModeChangeCancelled()
	{
		openDevices([](QWidget *d) {
			QTest::mouseClick(child<QRadioButton>(d, "ALSA"), Qt::LeftButton);

			withDialogs([d] { QTest::mouseClick(d->findChild<QPushButton *>("okButton"), Qt::LeftButton); }, {
				{ "restart question", [](QWidget *m) { clickBox(m, QMessageBox::Cancel); } },
				{ "changes not saved", [](QWidget *m) {
					QVERIFY2(describe(m).contains("not saved"), qPrintable(describe(m)));
					forceClose(m);
				} },
			});

			QVERIFY(d->isVisible());
			QVERIFY(child<QRadioButton>(d, "UDP")->isChecked());
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
		});
		QCOMPARE(SoundMode, 3);
		QCOMPARE(Closing, 0);
	}

	void devicesDialogWaterfallRangeCancelled()
	{
		int before = WaterfallMax;
		openDevices([](QWidget *d) {
			QComboBox *max = child<QComboBox>(d, "WaterfallMax");
			max->setCurrentIndex(max->currentIndex() == 0 ? 1 : 0);
			withDialog("restart question", [d] { QTest::mouseClick(d->findChild<QPushButton *>("okButton"), Qt::LeftButton); },
				[](QWidget *m) { clickBox(m, QMessageBox::Cancel); });
		});
		QCOMPARE(WaterfallMax, before);
		QCOMPARE(Closing, 0);
	}

	void devicesDialogOkSavesPorts()
	{
		int newKiss = freePort();
		openDevices([newKiss](QWidget *d) {
			setText(child<QLineEdit>(d, "KISSPort"), QString::number(newKiss));
			setText(child<QLineEdit>(d, "txLatency"), "75");
			QTest::mouseClick(child<QPushButton>(d, "okButton"), Qt::LeftButton);
		});

		QCOMPARE(KISSPort, newKiss);
		QCOMPARE(txLatency, 75);
		QTRY_VERIFY(w->windowTitle().contains(QString("/%1*").arg(newKiss)));
		QTRY_COMPARE(iniOnDisk("KISS", "Port").toInt(), newKiss);
		kissPort = newKiss;
	}

	void devicesDialogTextLimitsFitBuffers()
	{
		openDevices([](QWidget *d) {
			struct { const char *name; int size; } fields[] = {
				{ "PTTOn", 128 }, { "PTTOff", 128 }, { "UDPTXHost", 64 }, { "UDPTXPort", 32 }, { "VIDPID", 256 },
			};
			QStringList bad;
			auto check = [&bad](const QString &name, QLineEdit *e, int size) {
				if (!e)
					bad << "no field " + name;
				else if (e->maxLength() >= size)
					bad << QString("%1 accepts %2 chars into a %3-byte buffer").arg(name).arg(e->maxLength()).arg(size);
			};
			for (auto &f : fields)
				check(f.name, d->findChild<QLineEdit *>(f.name), f.size);

			// Editable combo boxes.
			check("PTTPort", child<QComboBox>(d, "PTTPort")->lineEdit(), 80);
			check("SixPackSerial", child<QComboBox>(d, "SixPackSerial")->lineEdit(), 256);

			// PTTOn holds the rigctld / FLRig host name for those PTT types.
			QComboBox *ptt = child<QComboBox>(d, "PTTPort");
			for (const char *type : { "HAMLIB", "FLRIG" })
			{
				ptt->setCurrentIndex(ptt->findText(type));
				check(QString("PTTOn (%1 host)").arg(type), d->findChild<QLineEdit *>("PTTOn"), 32);
			}
			QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton);
			QVERIFY2(bad.isEmpty(), qPrintable(bad.join("; ")));
		});
	}

	void devicesDialogEscape()
	{
		openDevices([](QWidget *d) { QTest::keyClick(d, Qt::Key_Escape); });
		openDevices([](QWidget *d) { QTest::mouseClick(child<QPushButton>(d, "cancelButton"), Qt::LeftButton); });
	}

	// ---- Other menu entries

	void fontDialog()
	{
		QTextEdit *mon = w->findChild<QTextEdit *>("monWindow");
		QFont before = mon->font();

		withDialog("font (cancel)", [] { clickMenu("Settings", "Setup Font"); },
			[](QWidget *m) { QVERIFY(qobject_cast<QFontDialog *>(m)); forceClose(m); });
		QTest::qWait(50);
		QCOMPARE(mon->font().pointSize(), before.pointSize());

		withDialog("font (ok)", [] { clickMenu("Settings", "Setup Font"); }, [](QWidget *m) {
			QFontDialog *fd = qobject_cast<QFontDialog *>(m);
			QVERIFY(fd);
			QFont f = fd->currentFont();
			f.setPointSize(14);
			fd->setCurrentFont(f);
			fd->accept();
		});
		QTRY_COMPARE(mon->font().pointSize(), 14);
		QTRY_COMPARE(iniOnDisk("General", "PointSize").toInt(), 14);
	}

	void calibrationDialog()
	{
		withDialog("Calibration", [] { clickMenu("Calibration"); }, [](QWidget *d) {
			QTest::mouseClick(child<QPushButton>(d, "Low_A"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[0]), 1);
			QTest::qWait(300);
			QTest::mouseClick(child<QPushButton>(d, "Both_A"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[0]), 3);
			QTest::qWait(300);
			QTest::mouseClick(child<QPushButton>(d, "Stop_A"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[0]), 0);

			QTest::mouseClick(child<QPushButton>(d, "High_B"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[1]), 2);
			QTest::qWait(300);
			QTest::mouseClick(child<QPushButton>(d, "Stop_B"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[1]), 0);

			// Channels C and D have no sound channel in this setup.
			for (const char *n : { "Low_C", "Stop_C", "High_D", "Stop_D" })
				QTest::mouseClick(child<QPushButton>(d, n), Qt::LeftButton);
			QTest::qWait(300);

			forceClose(d);
		});
		QTest::qWait(300);
		for (int c = 0; c < 4; c++)
			QCOMPARE(int(calib_mode[c]), 0);
	}

	void calibration1500ToneFinishes()
	{
		withDialog("Calibration", [] { clickMenu("Calibration"); }, [](QWidget *d) {
			QTest::mouseClick(child<QPushButton>(d, "Cal1500"), Qt::LeftButton);
			QCOMPARE(int(calib_mode[0]), 4);
			forceClose(d);
		});
		// The tone is sent as a CW ID; the mode must clear when it ends,
		// or the calibration buttons stay locked out.
		QTRY_COMPARE_WITH_TIMEOUT(int(calib_mode[0]), 0, 15000);
	}

	void importSettingsCancelled()
	{
		withDialog("import file chooser", [] { clickMenu("Settings", "Import SoundModem Settings..."); },
			[](QWidget *m) { QVERIFY(qobject_cast<QFileDialog *>(m)); forceClose(m); });
	}

	void importSettingsBadFile()
	{
		QString bad = scratch->filePath("not-a-soundmodem.ini");
		QFile f(bad);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("[Nothing]\nfoo=1\n");
		f.close();

		withDialogs([] { clickMenu("Settings", "Import SoundModem Settings..."); }, {
			{ "import file chooser", [bad](QWidget *m) {
				QFileDialog *fd = qobject_cast<QFileDialog *>(m);
				QVERIFY(fd);
				// Open the folder, then type just the name: a full path in
				// the name box isn't accepted everywhere (macOS temp dirs
				// are behind a symlink).
				fd->setDirectory(QFileInfo(bad).absolutePath());
				QLineEdit *name = fd->findChild<QLineEdit *>("fileNameEdit");
				QVERIFY(name);
				setText(name, QFileInfo(bad).fileName());
				QTest::keyClick(name, Qt::Key_Return);
			} },
			{ "import failure", [](QWidget *m) {
				QVERIFY2(qobject_cast<QMessageBox *>(m), qPrintable(describe(m)));
				forceClose(m);
			} },
		});
		QCOMPARE(SoundMode, 3);				// nothing imported
		QCOMPARE(iniOnDisk("KISS", "Port").toInt(), kissPort);
	}

	void minimizeToTrayToggle()
	{
		int before = MintoTray;
		withDialog("restart note", [] { clickMenu("Settings", "Minimize to Tray"); },
			[](QWidget *m) { forceClose(m); });
		QCOMPARE(MintoTray, !before);
		QTRY_COMPARE(iniOnDisk("Init", "MinimizetoTray").toInt(), int(!before));

		withDialog("restart note", [] { clickMenu("Settings", "Minimize to Tray"); },
			[](QWidget *m) { forceClose(m); });
		QCOMPARE(MintoTray, before);
	}

	void resizeWindow()
	{
		QTextEdit *mon = w->findChild<QTextEdit *>("monWindow");
		for (QSize s : { QSize(500, 300), QSize(1400, 900), QSize(200, 150), QSize(1000, 700) })
		{
			w->resize(s);
			QTest::qWait(100);
			QVERIFY2(mon->geometry().right() <= w->width(), qPrintable(QString("monitor wider than window at %1x%2").arg(s.width()).arg(s.height())));
		}
	}

	void minimizeAndRestore()
	{
		w->showMinimized();
		QTest::qWait(100);
		w->showNormal();
		QTest::qWait(100);
		QVERIFY(w->isVisible());
	}

	// Last: closing the main window must stop the modem and quit the app.
	void closeWindowQuitsApp()
	{
		QVERIFY(w->close());
		QTRY_VERIFY_WITH_TIMEOUT(t->isFinished(), 5000);

		QVERIFY(!iniOnDisk("General", "geometry").isEmpty());

		// The constructor restores the constellation window from
		// "constellationgeometry"; closing must save under that same key.
		QVERIFY2(!iniOnDisk("General", "constellationgeometry").isEmpty(),
			"constellation window position is saved under a key that is never read back");
	}
};

// ---------------------------------------------------------------------------

static int testResult = -1;
static QStringList testArgs;
static std::atomic<long long> deadline{0};

static void runTests()
{
	modals = new ModalDriver;
	GuiTest test;
	testResult = QTest::qExec(&test, testArgs);
	deadline = 0;
	delete modals;
	modals = nullptr;

	// closeWindowQuitsApp normally ends the app. If it was skipped or the
	// app is still running, end it so the process returns.
	QTimer::singleShot(3000, [] {
		fprintf(stderr, "test_gui: app did not quit after its window closed\n");
		if (testResult == 0)
			testResult = 1;
		qApp->exit(0);
	});
}

int main(int argc, char *argv[])
{
	if (!qEnvironmentVariableIsSet("SMP_GUI_TEST_VISIBLE") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
		qputenv("QT_QPA_PLATFORM", "offscreen");

	for (int i = 0; i < argc; i++)
		testArgs << QString::fromLocal8Bit(argv[i]);

	scratch = new QTemporaryDir;
	if (!scratch->isValid())
		return 2;

	iniPath = scratch->filePath("QtSoundModem.ini");
	agwPort = freePort();
	kissPort = freePort();
	udpRxPort = freePort();
	udpTxPort = freePort();

	{
		QFile f(iniPath);
		if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
			return 2;
		f.write(QString(
			"[Init]\n"
			"SoundMode=3\n"
			"UDPClientPort=%1\nUDPServerPort=%2\nTXPort=%2\nUDPHost=127.0.0.1\nUDPServer=false\n"
			"MinimizetoTray=0\nPTT=None\n"
			"[AGWHost]\nServer=true\nPort=%3\n"
			"[KISS]\nServer=true\nPort=%4\n"
			"[Modem]\nsoundChannel1=1\nsoundChannel2=2\nsoundChannel3=0\nsoundChannel4=0\n"
			"ModemType1=%5\nModemType2=%5\n")
			.arg(udpRxPort).arg(udpTxPort).arg(agwPort).arg(kissPort).arg(int(SPEED_1200)).toUtf8());
	}

	QDir::setCurrent(scratch->path());		// logs go here, not into the source tree

	// Kill the run if one step hangs (e.g. a dialog nobody closes).
	std::thread([] {
		for (;;)
		{
			std::this_thread::sleep_for(std::chrono::seconds(1));
			long long d = deadline;
			long long now = std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count();
			if (d && now > d)
			{
				fprintf(stderr, "test_gui: timed out (hung GUI?)\n");
				fflush(stderr);
				_Exit(3);
			}
		}
	}).detach();
	deadline = std::chrono::duration_cast<std::chrono::seconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count() + 240;

	// Keep the menu bar inside the window on macOS too, so it can be clicked.
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar);

	// Start the tests once the app's event loop is running.
	qAddPreRoutine([] { QMetaObject::invokeMethod(qApp, runTests, Qt::QueuedConnection); });

	QByteArray prog = argv[0], cfgFlag = "--config", cfg = iniPath.toLocal8Bit();
	char *appArgv[] = { prog.data(), cfgFlag.data(), cfg.data(), nullptr };
	int appArgc = 3;

	int appResult = smp_app_main(appArgc, appArgv);

	printf("test_gui: app exited with %d, tests %s\n", appResult, testResult == 0 ? "passed" : "FAILED");
	fflush(stdout);

	// Skip global destructors: the app's worker threads and leaked objects
	// are not built to be torn down.
	_Exit(testResult == 0 && appResult == 0 ? 0 : 1);
}

#include "test_gui.moc"
