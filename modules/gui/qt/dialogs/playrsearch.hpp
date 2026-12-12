/*****************************************************************************
 * playrsearch.hpp : playr search dialog
 ****************************************************************************
 * Copyright (C) 2026 the VideoLAN team
 * $Id$
 *
 * Authors: playr contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#ifndef QVLC_PLAYRSEARCH_DIALOG_H_
#define QVLC_PLAYRSEARCH_DIALOG_H_ 1

#include "util/qvlcframe.hpp"
#include "util/singleton.hpp"

#include <QProcess>
#include <QVector>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

struct PlayrMatch
{
    int index = 0;
    QString title;
    QString describe;
    QString episodeTitle;
    QString source;
    QString engine;
    QString magnet;
    QString pageUrl;
    QString identifier;
    bool hasQuality = false;
    int quality = 0;
    int seeds = 0;
};

struct PlayrHistoryEntry
{
    QString title;
    QString kind;
    bool hasSeason = false;
    int season = 0;
    bool hasEpisode = false;
    int episode = 0;
    bool hasPosition = false;
    qint64 positionSecs = 0;
};

class PlayrSearchDialog : public QVLCDialog, public Singleton<PlayrSearchDialog>
{
    Q_OBJECT
private:
    PlayrSearchDialog( intf_thread_t * );
    virtual ~PlayrSearchDialog();

    enum CaptureKind { CaptureNone, CaptureSearch, CaptureHistory,
                       CapturePrintUrl };
    enum ServeKind { ServeNone, ServeMagnet, ServeFind };

    QLineEdit *searchEdit;
    QComboBox *qualityCombo;
    QLineEdit *seasonEdit;
    QLineEdit *episodeEdit;
    QPushButton *searchButton;
    QListWidget *resultsList;
    QLabel *statusLabel;
    QPushButton *playButton;
    QPushButton *nextButton;
    QPushButton *continueButton;
    QListWidget *historyList;
    QPushButton *historyRefreshButton;
    QPushButton *historyPlayButton;

    QVector<PlayrMatch> matches;
    QVector<PlayrHistoryEntry> historyEntries;

    QString searchedQuery;
    int searchedQuality = 0; /* 0 = unset */
    int searchedSeason = 0;
    int searchedEpisode = 0;

    QProcess *captureProcess;
    CaptureKind captureKind;
    PlayrMatch captureMatch; /* row being played for print-url */

    QProcess *serveProcess;
    ServeKind serveKind;
    PlayrMatch serveMatch;
    QString serveBuffer;
    bool servePlayed;

    QString resolvePlayr() const;
    bool parseFields( int *quality, int *season, int *episode,
                      QString *error ) const;
    void appendParamArgs( QStringList *args, int quality, int season,
                          int episode ) const;
    void appendSearchedParamArgs( QStringList *args ) const;
    void setStatus( const QString &text );
    void setBusy( bool busy );
    QString firstErrorLine( QProcess *process ) const;

    bool startCapture( CaptureKind kind, const QStringList &args,
                       const PlayrMatch &match = PlayrMatch() );
    void startServe( ServeKind kind, const QStringList &args,
                     const PlayrMatch &match );
    void killServe();
    void fallbackDetach( const PlayrMatch &match, const QString &reason );
    bool spawnDetached( const QStringList &args );
    void playUrl( const QString &url, const PlayrMatch &match );

    /* Mirrors playr.lua primary_text/secondary_text/history_row_text. */
    static QString primaryText( const PlayrMatch &match );
    static QString secondaryText( const PlayrMatch &match );
    static QString formatPosition( qint64 secs );
    static QString historyRowText( const PlayrHistoryEntry &entry );

protected:
    void showEvent( QShowEvent *event ) override;
    void closeEvent( QCloseEvent *event ) override;
    void keyPressEvent( QKeyEvent *event ) override;

private slots:
    void doSearch();
    void doPlay();
    void onResultActivated( QListWidgetItem *item );
    void onResultSelected( QListWidgetItem *item );
    void doNext();
    void doContinue();
    void refreshHistory();
    void doHistoryPlay();
    void onHistoryActivated( QListWidgetItem *item );
    void onCaptureFinished( int exitCode, QProcess::ExitStatus status );
    void onCaptureError( QProcess::ProcessError error );
    void onServeReadyRead();
    void onServeFinished( int exitCode, QProcess::ExitStatus status );
    void onServeError( QProcess::ProcessError error );
    void hideDialog();

    void close() override;
    void cancel() override;

    friend class Singleton<PlayrSearchDialog>;
public:
    void toggleVisible();
};

#endif
