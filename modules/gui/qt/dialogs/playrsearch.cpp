/*****************************************************************************
 * playrsearch.cpp : playr search dialog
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
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "dialogs/playrsearch.hpp"

#include "recents.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

/* Quality presets offered by the combo box; item data 0 means Auto. */
static const int playrQualities[] = { 0, 144, 240, 360, 480, 720, 1080, 1440, 2160, 4320 };

static QString trimmedFieldOrEmpty( QJsonObject const &obj, const char *key )
{
    const QJsonValue v = obj.value( QLatin1String( key ) );
    return ( v.isString() ) ? v.toString() : QString();
}

static bool parseOptionalField( const QString &text, const QString &field,
                                int *value, QString *error )
{
    const QString t = text.trimmed();
    *value = 0;
    if( t.isEmpty() )
        return true;
    bool ok = false;
    const int n = t.toInt( &ok );
    if( !ok || n < 0 )
    {
        *error = qtr( "%1 must be a number (0 or empty = unset)." ).arg( field );
        return false;
    }
    *value = n; /* 0 means unset, mirroring playr.lua */
    return true;
}

PlayrSearchDialog::PlayrSearchDialog( intf_thread_t *_p_intf )
    /* No parent widget, like the other DialogsProvider-killed
     * singletons (QVLCFrame uses QWidget(NULL)): MainInterface is
     * deleted before DialogsProvider::killInstance(), and a parent
     * here would make QObject destroy this dialog first, leaving
     * Singleton::m_instance dangling for the second delete. */
    : QVLCDialog( NULL, _p_intf ),
      captureProcess( NULL ), captureKind( CaptureNone ),
      serveProcess( NULL ), serveKind( ServeNone ), servePlayed( false )
{
    setWindowTitle( qtr( "playr Search" ) );
    setWindowRole( "vlc-playr-search" );
    resize( 720, 560 );

    QVBoxLayout *mainLayout = new QVBoxLayout( this );

    QHBoxLayout *searchRow = new QHBoxLayout();
    searchRow->addWidget( new QLabel( qtr( "Search:" ) ) );
    searchEdit = new QLineEdit();
    searchEdit->setPlaceholderText( qtr( "Title to search for" ) );
    searchRow->addWidget( searchEdit, 1 );
    searchButton = new QPushButton( qtr( "&Search" ) );
    searchButton->setDefault( true );
    searchRow->addWidget( searchButton );
    mainLayout->addLayout( searchRow );

    QHBoxLayout *controlsRow = new QHBoxLayout();
    controlsRow->addWidget( new QLabel( qtr( "Quality:" ) ) );
    qualityCombo = new QComboBox();
    qualityCombo->addItem( qtr( "Auto" ), 0 );
    for( unsigned i = 1; i < sizeof( playrQualities ) / sizeof( playrQualities[0] ); ++i )
        qualityCombo->addItem( QString::number( playrQualities[i] ), playrQualities[i] );
    controlsRow->addWidget( qualityCombo );
    controlsRow->addWidget( new QLabel( qtr( "Season:" ) ) );
    seasonEdit = new QLineEdit();
    seasonEdit->setMaximumWidth( 64 );
    seasonEdit->setPlaceholderText( qtr( "0" ) );
    controlsRow->addWidget( seasonEdit );
    controlsRow->addWidget( new QLabel( qtr( "Episode:" ) ) );
    episodeEdit = new QLineEdit();
    episodeEdit->setMaximumWidth( 64 );
    episodeEdit->setPlaceholderText( qtr( "0" ) );
    controlsRow->addWidget( episodeEdit );
    controlsRow->addStretch( 1 );
    mainLayout->addLayout( controlsRow );

    resultsList = new QListWidget();
    mainLayout->addWidget( resultsList, 1 );

    QHBoxLayout *playRow = new QHBoxLayout();
    playButton = new QPushButton( qtr( "&Play" ) );
    nextButton = new QPushButton( qtr( "Next &episode" ) );
    continueButton = new QPushButton( qtr( "&Continue" ) );
    playRow->addWidget( playButton );
    playRow->addWidget( nextButton );
    playRow->addWidget( continueButton );
    playRow->addStretch( 1 );
    mainLayout->addLayout( playRow );

    statusLabel = new QLabel( qtr( "Type a search and press Search." ) );
    statusLabel->setWordWrap( true );
    mainLayout->addWidget( statusLabel );

    QHBoxLayout *historyRow = new QHBoxLayout();
    historyRow->addWidget( new QLabel( qtr( "History" ) ) );
    historyRefreshButton = new QPushButton( qtr( "&Refresh" ) );
    historyPlayButton = new QPushButton( qtr( "Play history" ) );
    historyRow->addWidget( historyRefreshButton );
    historyRow->addWidget( historyPlayButton );
    historyRow->addStretch( 1 );
    mainLayout->addLayout( historyRow );

    historyList = new QListWidget();
    mainLayout->addWidget( historyList, 1 );

    connect( searchButton, &QPushButton::clicked, this, &PlayrSearchDialog::doSearch );
    connect( searchEdit, &QLineEdit::returnPressed, this, &PlayrSearchDialog::doSearch );
    connect( playButton, &QPushButton::clicked, this, &PlayrSearchDialog::doPlay );
    connect( nextButton, &QPushButton::clicked, this, &PlayrSearchDialog::doNext );
    connect( continueButton, &QPushButton::clicked, this, &PlayrSearchDialog::doContinue );
    connect( historyRefreshButton, &QPushButton::clicked, this, &PlayrSearchDialog::refreshHistory );
    connect( historyPlayButton, &QPushButton::clicked, this, &PlayrSearchDialog::doHistoryPlay );
    connect( resultsList, &QListWidget::itemActivated, this, &PlayrSearchDialog::onResultActivated );
    connect( resultsList, &QListWidget::itemDoubleClicked, this, &PlayrSearchDialog::onResultActivated );
    connect( resultsList, &QListWidget::currentItemChanged, this, &PlayrSearchDialog::onResultSelected );
    connect( historyList, &QListWidget::itemActivated, this, &PlayrSearchDialog::onHistoryActivated );
    connect( historyList, &QListWidget::itemDoubleClicked, this, &PlayrSearchDialog::onHistoryActivated );

    captureProcess = new QProcess( this );
    connect( captureProcess, QOverload<int, QProcess::ExitStatus>::of( &QProcess::finished ),
             this, &PlayrSearchDialog::onCaptureFinished );
    connect( captureProcess, &QProcess::errorOccurred, this, &PlayrSearchDialog::onCaptureError );

    QVLCTools::restoreWidgetPosition( p_intf, "playrsearchdialog", this );
    setMinimumSize( 640, 480 );
    resize( 720, 560 );
}

PlayrSearchDialog::~PlayrSearchDialog()
{
    killServe();
    if( captureProcess )
    {
        captureProcess->disconnect();
        if( captureProcess->state() != QProcess::NotRunning )
            captureProcess->kill();
    }
    if( serveProcess )
    {
        serveProcess->disconnect();
        if( serveProcess->state() != QProcess::NotRunning )
            serveProcess->kill();
    }
    QVLCTools::saveWidgetPosition( p_intf, "playrsearchdialog", this );
}

void PlayrSearchDialog::toggleVisible()
{
    QVLCDialog::toggleVisible();
    if( isVisible() )
        activateWindow();
}

void PlayrSearchDialog::showEvent( QShowEvent *event )
{
    QDialog::showEvent( event );
    refreshHistory();
    searchEdit->setFocus();
}

void PlayrSearchDialog::closeEvent( QCloseEvent *event )
{
    killServe();
    QDialog::closeEvent( event );
}

void PlayrSearchDialog::hideDialog()
{
    killServe();
    hide();
}

void PlayrSearchDialog::close()
{
    hideDialog();
}

void PlayrSearchDialog::cancel()
{
    hideDialog();
}

void PlayrSearchDialog::keyPressEvent( QKeyEvent *event )
{
    if( event->key() == Qt::Key_Escape )
    {
        hideDialog();
        return;
    }
    if( event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter )
    {
        if( focusWidget() == resultsList )
        {
            doPlay();
            return;
        }
        if( focusWidget() == historyList )
        {
            doHistoryPlay();
            return;
        }
        doSearch();
        return;
    }
    QDialog::keyPressEvent( event );
}

QString PlayrSearchDialog::resolvePlayr() const
{
    const QString env = qEnvironmentVariable( "PLAYR_BIN" );
    if( !env.trimmed().isEmpty() )
        return env;
    const QString sibling = QCoreApplication::applicationDirPath() + "/playr";
    if( QFileInfo::exists( sibling ) )
        return sibling;
    return QStringLiteral( "playr" );
}

void PlayrSearchDialog::setStatus( const QString &text )
{
    statusLabel->setText( text );
}

void PlayrSearchDialog::setBusy( bool busy )
{
    searchButton->setEnabled( !busy );
    playButton->setEnabled( !busy );
}

QString PlayrSearchDialog::firstErrorLine( QProcess *process ) const
{
    const QString err = QString::fromUtf8( process->readAllStandardError() ).trimmed();
    if( err.isEmpty() )
        return QString();
    return err.split( QLatin1Char( '\n' ) ).first().trimmed();
}

bool PlayrSearchDialog::parseFields( int *quality, int *season, int *episode,
                                     QString *error ) const
{
    *quality = qualityCombo->currentData().toInt();
    if( !parseOptionalField( seasonEdit->text(), qtr( "Season" ), season, error ) )
        return false;
    if( !parseOptionalField( episodeEdit->text(), qtr( "Episode" ), episode, error ) )
        return false;
    if( *episode != 0 && *season == 0 )
    {
        *error = qtr( "Episode needs a season: set Season first (0/empty = unset)." );
        return false;
    }
    return true;
}

void PlayrSearchDialog::appendParamArgs( QStringList *args, int quality,
                                         int season, int episode ) const
{
    if( quality != 0 )
    {
        args->append( "--quality" );
        args->append( QString::number( quality ) );
    }
    if( season != 0 )
    {
        args->append( "--season" );
        args->append( QString::number( season ) );
    }
    if( episode != 0 )
    {
        args->append( "--episode" );
        args->append( QString::number( episode ) );
    }
}

void PlayrSearchDialog::appendSearchedParamArgs( QStringList *args ) const
{
    appendParamArgs( args, searchedQuality, searchedSeason, searchedEpisode );
}

bool PlayrSearchDialog::spawnDetached( const QStringList &args )
{
    const QString program = resolvePlayr();
    const bool ok = QProcess::startDetached( program, args );
    if( !ok )
        setStatus( qtr( "Could not start playr (%1). Is PLAYR_BIN set?" ).arg( program ) );
    return ok;
}

bool PlayrSearchDialog::startCapture( CaptureKind kind, const QStringList &args,
                                      const PlayrMatch &match )
{
    /* Re-entry guard: Enter in the search field fires both
     * QLineEdit::returnPressed and this dialog's keyPressEvent, and
     * killing the just-started process here would lose its output.
     * Ignore the second invocation instead. */
    if( captureProcess->state() != QProcess::NotRunning )
        return false;
    captureKind = kind;
    captureMatch = match;
    const QString program = resolvePlayr();
    captureProcess->setProgram( program );
    captureProcess->setArguments( args );
    captureProcess->start();
    if( captureProcess->state() == QProcess::NotRunning )
    {
        setStatus( qtr( "Could not start playr (%1). Is PLAYR_BIN set?" ).arg( program ) );
        setBusy( false );
        captureKind = CaptureNone;
        return false;
    }
    return true;
}

void PlayrSearchDialog::doSearch()
{
    if( captureProcess->state() != QProcess::NotRunning )
        return;
    const QString query = searchEdit->text().trimmed();
    if( query.isEmpty() )
    {
        setStatus( qtr( "Enter a search query first." ) );
        return;
    }
    int quality = 0, season = 0, episode = 0;
    QString error;
    if( !parseFields( &quality, &season, &episode, &error ) )
    {
        setStatus( error );
        return;
    }
    searchedQuery = query;
    searchedQuality = quality;
    searchedSeason = season;
    searchedEpisode = episode;

    QStringList args;
    args << "find" << query << "--list" << "--json";
    appendParamArgs( &args, quality, season, episode );

    setStatus( qtr( "Searching for \"%1\"…" ).arg( query ) );
    setBusy( true );
    if( !startCapture( CaptureSearch, args ) )
        return;
}

void PlayrSearchDialog::refreshHistory()
{
    if( captureProcess->state() != QProcess::NotRunning )
        return;
    setBusy( true );
    setStatus( qtr( "Loading history…" ) );
    const QStringList args = QStringList() << "history" << "--json";
    if( !startCapture( CaptureHistory, args ) )
        setBusy( false );
}

void PlayrSearchDialog::onCaptureError( QProcess::ProcessError error )
{
    if( error != QProcess::FailedToStart || captureKind == CaptureNone )
        return;
    const CaptureKind kind = captureKind;
    captureKind = CaptureNone;
    setBusy( false );
    const QString program = resolvePlayr();
    if( kind == CaptureSearch )
        setStatus( qtr( "Search failed: could not start playr (%1). Is PLAYR_BIN set?" ).arg( program ) );
    else if( kind == CaptureHistory )
        setStatus( qtr( "History failed: could not start playr (%1). Is PLAYR_BIN set?" ).arg( program ) );
    else if( kind == CapturePrintUrl )
        fallbackDetach( captureMatch, qtr( "playr --print-url failed to start" ) );
}

void PlayrSearchDialog::onCaptureFinished( int exitCode, QProcess::ExitStatus status )
{
    const CaptureKind kind = captureKind;
    captureKind = CaptureNone;
    setBusy( false );
    if( kind == CaptureNone )
        return;

    const QString out = QString::fromUtf8( captureProcess->readAllStandardOutput() );
    const QString errLine = firstErrorLine( captureProcess );
    const bool crashed = ( status != QProcess::NormalExit );

    if( kind == CaptureSearch )
    {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson( out.toUtf8(), &parseError );
        if( crashed || exitCode != 0 || doc.isNull() || !doc.object().contains( "matches" ) )
        {
            matches.clear();
            resultsList->clear();
            QString msg = errLine;
            if( msg.isEmpty() )
            {
                if( !doc.isNull() && doc.object().contains( "error" ) )
                    msg = doc.object().value( "error" ).toString();
                else if( doc.isNull() )
                    msg = qtr( "invalid JSON from playr (%1)" ).arg( parseError.errorString() );
                else
                    msg = qtr( "playr JSON has no \"matches\" array." );
            }
            setStatus( qtr( "Search failed%1: %2" )
                       .arg( exitCode != 0 ? qtr( " (playr exit %1)" ).arg( exitCode ) : QString() )
                       .arg( msg ) );
            return;
        }
        matches.clear();
        const QJsonArray arr = doc.object().value( "matches" ).toArray();
        for( const QJsonValue &v : arr )
        {
            const QJsonObject o = v.toObject();
            PlayrMatch m;
            m.index = o.value( "index" ).toInt( 0 );
            m.title = trimmedFieldOrEmpty( o, "title" );
            m.describe = trimmedFieldOrEmpty( o, "describe" );
            if( m.describe.isEmpty() )
                m.describe = m.title;
            m.episodeTitle = trimmedFieldOrEmpty( o, "episode_title" );
            m.source = trimmedFieldOrEmpty( o, "source" );
            m.engine = trimmedFieldOrEmpty( o, "engine" );
            m.magnet = trimmedFieldOrEmpty( o, "magnet" );
            m.pageUrl = trimmedFieldOrEmpty( o, "page_url" );
            m.identifier = trimmedFieldOrEmpty( o, "identifier" );
            m.hasQuality = o.value( "quality" ).isDouble();
            m.quality = o.value( "quality" ).toInt( 0 );
            m.seeds = o.value( "seeds" ).toInt( 0 );
            matches.append( m );
        }
        resultsList->clear();
        for( int i = 0; i < matches.size(); ++i )
            resultsList->addItem( primaryText( matches[i] ) );
        if( !matches.isEmpty() )
            resultsList->setCurrentRow( 0 );
        setStatus( qtr( "%1 match(es) for \"%2\"" ).arg( matches.size() ).arg( searchedQuery ) );
        return;
    }

    if( kind == CaptureHistory )
    {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson( out.toUtf8(), &parseError );
        if( crashed || exitCode != 0 || doc.isNull() || !doc.object().contains( "entries" ) )
        {
            QString msg = errLine;
            if( msg.isEmpty() )
                msg = doc.isNull() ? qtr( "invalid JSON from playr (%1)" ).arg( parseError.errorString() )
                                   : qtr( "playr JSON has no \"entries\" array." );
            setStatus( qtr( "History failed: %1" ).arg( msg ) );
            return;
        }
        historyEntries.clear();
        const QJsonArray arr = doc.object().value( "entries" ).toArray();
        for( const QJsonValue &v : arr )
        {
            const QJsonObject o = v.toObject();
            PlayrHistoryEntry e;
            e.title = trimmedFieldOrEmpty( o, "title" );
            e.kind = trimmedFieldOrEmpty( o, "kind" );
            e.hasSeason = o.value( "season" ).isDouble();
            e.season = o.value( "season" ).toInt( 0 );
            e.hasEpisode = o.value( "episode" ).isDouble();
            e.episode = o.value( "episode" ).toInt( 0 );
            e.hasPosition = o.value( "position_secs" ).isDouble();
            e.positionSecs = static_cast<qint64>( o.value( "position_secs" ).toDouble() );
            historyEntries.append( e );
        }
        historyList->clear();
        for( int i = 0; i < historyEntries.size(); ++i )
            historyList->addItem( historyRowText( historyEntries[i] ) );
        if( statusLabel->text() == qtr( "Loading history…" ) )
            setStatus( qtr( "Type a search and press Search." ) );
        return;
    }

    if( kind == CapturePrintUrl )
    {
        const QStringList lines = out.split( QLatin1Char( '\n' ) );
        QString url;
        for( const QString &line : lines )
        {
            url = line.trimmed();
            if( !url.isEmpty() )
                break;
        }
        if( !crashed && exitCode == 0 && !url.isEmpty() )
            playUrl( url, captureMatch );
        else
            fallbackDetach( captureMatch,
                            qtr( "playr --print-url failed%1" )
                                .arg( exitCode != 0 ? qtr( " (exit %1)" ).arg( exitCode ) : QString() ) );
    }
}

QString PlayrSearchDialog::primaryText( const PlayrMatch &match )
{
    QString text = !match.describe.isEmpty() ? match.describe : match.title;
    if( !match.episodeTitle.isEmpty() )
        text += qtr( " — \"%1\"" ).arg( match.episodeTitle );
    return text;
}

QString PlayrSearchDialog::secondaryText( const PlayrMatch &match )
{
    QStringList parts;
    if( !match.engine.isEmpty() )
        parts.append( match.engine );
    if( match.hasQuality )
        parts.append( qtr( "%1p" ).arg( match.quality ) );
    if( match.source == "archive" && !match.identifier.isEmpty() )
        parts.append( match.identifier );
    parts.append( qtr( "seeds %1" ).arg( match.seeds ) );
    return parts.join( " · " );
}

QString PlayrSearchDialog::formatPosition( qint64 secs )
{
    const qint64 h = secs / 3600;
    const qint64 m = ( secs % 3600 ) / 60;
    const qint64 s = secs % 60;
    return QStringLiteral( "%1:%2:%3" ).arg( h ).arg( m, 2, 10, QLatin1Char( '0' ) ).arg( s, 2, 10, QLatin1Char( '0' ) );
}

QString PlayrSearchDialog::historyRowText( const PlayrHistoryEntry &entry )
{
    QString text = entry.title;
    if( entry.kind == "episode" && entry.hasSeason && entry.hasEpisode )
        text += QStringLiteral( " S%1E%2" )
                    .arg( entry.season, 2, 10, QLatin1Char( '0' ) )
                    .arg( entry.episode, 2, 10, QLatin1Char( '0' ) );
    const QString pos = entry.hasPosition ? formatPosition( entry.positionSecs ) : QStringLiteral( "—" );
    return text + " · " + pos;
}

void PlayrSearchDialog::onResultSelected( QListWidgetItem *item )
{
    if( !item )
        return;
    const int row = resultsList->row( item );
    if( row < 0 || row >= matches.size() )
        return;
    setStatus( primaryText( matches[row] ) + " · " + secondaryText( matches[row] ) );
}

void PlayrSearchDialog::onResultActivated( QListWidgetItem *item )
{
    Q_UNUSED( item );
    doPlay();
}

void PlayrSearchDialog::playUrl( const QString &url, const PlayrMatch &match )
{
    /* NULL options: openMRLwithOptions handles it (see recents.cpp). */
    Q_UNUSED( match );
    Open::openMRLwithOptions( p_intf, url, NULL, true, true );
    setStatus( qtr( "Playing URL from playr…" ) );
}

void PlayrSearchDialog::fallbackDetach( const PlayrMatch &match, const QString &reason )
{
    QStringList args;
    args << "find" << searchedQuery << "--pick" << QString::number( match.index );
    appendSearchedParamArgs( &args );
    if( spawnDetached( args ) )
        setStatus( qtr( "Playing #%1 in a separate window via playr (%2)…" )
                   .arg( match.index ).arg( reason ) );
}

void PlayrSearchDialog::killServe()
{
    if( serveProcess )
    {
        serveProcess->disconnect();
        if( serveProcess->state() != QProcess::NotRunning )
            serveProcess->kill();
        serveProcess->waitForFinished( 1000 );
        delete serveProcess;
        serveProcess = NULL;
    }
    serveKind = ServeNone;
    serveBuffer.clear();
    servePlayed = false;
}

void PlayrSearchDialog::startServe( ServeKind kind, const QStringList &args,
                                    const PlayrMatch &match )
{
    killServe();
    serveKind = kind;
    serveMatch = match;
    serveBuffer.clear();
    servePlayed = false;
    serveProcess = new QProcess( this );
    connect( serveProcess, &QProcess::readyReadStandardOutput,
             this, &PlayrSearchDialog::onServeReadyRead );
    connect( serveProcess, QOverload<int, QProcess::ExitStatus>::of( &QProcess::finished ),
             this, &PlayrSearchDialog::onServeFinished );
    connect( serveProcess, &QProcess::errorOccurred, this, &PlayrSearchDialog::onServeError );
    serveProcess->setProgram( resolvePlayr() );
    serveProcess->setArguments( args );
    serveProcess->start();
    setStatus( qtr( "Starting playr serve…" ) );
}

void PlayrSearchDialog::onServeError( QProcess::ProcessError error )
{
    if( error != QProcess::FailedToStart || serveKind == ServeNone )
        return;
    const PlayrMatch match = serveMatch;
    killServe();
    fallbackDetach( match, qtr( "serve failed to start" ) );
}

void PlayrSearchDialog::onServeFinished( int exitCode, QProcess::ExitStatus status )
{
    Q_UNUSED( status );
    if( servePlayed || serveKind == ServeNone )
        return;
    /* Process ended before delivering URL+PID lines. */
    const PlayrMatch match = serveMatch;
    const QString errLine = serveProcess ? firstErrorLine( serveProcess ) : QString();
    killServe();
    fallbackDetach( match, errLine.isEmpty()
                             ? qtr( "serve failed (exit %1)" ).arg( exitCode )
                             : qtr( "serve failed: %1" ).arg( errLine ) );
}

void PlayrSearchDialog::onServeReadyRead()
{
    if( !serveProcess || servePlayed )
        return;
    serveBuffer += QString::fromUtf8( serveProcess->readAllStandardOutput() );
    const QStringList lines = serveBuffer.split( QLatin1Char( '\n' ) );
    if( lines.size() < 2 )
        return;
    const QString url = lines[0].trimmed();
    const QString pidLine = lines.size() > 1 ? lines[1].trimmed() : QString();
    static const QRegularExpression pidRe( QStringLiteral( "^PID\\s+(\\d+)\\s*$" ) );
    const QRegularExpressionMatch pidMatch = pidRe.match( pidLine );
    if( url.isEmpty() || !pidMatch.hasMatch() )
    {
        const PlayrMatch match = serveMatch;
        killServe();
        fallbackDetach( match, qtr( "serve response is missing its URL/PID lines" ) );
        return;
    }
    servePlayed = true;
    const QString pid = pidMatch.captured( 1 );
    playUrl( url, serveMatch );
    setStatus( qtr( "Playing via playr serve (pid %1)…" ).arg( pid ) );
    /* serveProcess stays alive (stored) until next play / dialog close. */
}

void PlayrSearchDialog::doPlay()
{
    const int row = resultsList->currentRow();
    if( row < 0 || row >= matches.size() )
    {
        setStatus( qtr( "Select a result first, then press Play." ) );
        return;
    }
    const PlayrMatch match = matches[row];
    setStatus( primaryText( match ) + " · " + secondaryText( match ) );

    /* Dispatch mirrors playr.lua decide_play(). */
    if( match.source == "archive" )
    {
        if( captureProcess->state() != QProcess::NotRunning )
            return;
        killServe();
        QStringList args;
        args << "find" << searchedQuery << "--pick" << QString::number( match.index ) << "--print-url";
        appendSearchedParamArgs( &args );
        setBusy( true );
        if( startCapture( CapturePrintUrl, args, match ) )
            setStatus( qtr( "Resolving URL via playr --print-url…" ) );
    }
    else if( match.source == "magnet" && !match.magnet.isEmpty() )
    {
        startServe( ServeMagnet, QStringList() << "--serve" << match.magnet, match );
    }
    else if( match.source == "magnet" || match.source == "page" )
    {
        QStringList args;
        args << "find" << searchedQuery << "--serve-find" << "--pick" << QString::number( match.index );
        appendSearchedParamArgs( &args );
        startServe( ServeFind, args, match );
    }
    else
    {
        fallbackDetach( match, qtr( "no in-VLC play path for source '%1'" ).arg( match.source ) );
    }
}

void PlayrSearchDialog::doNext()
{
    if( spawnDetached( QStringList() << "--next" ) )
        setStatus( qtr( "Playing next episode via playr…" ) );
}

void PlayrSearchDialog::doContinue()
{
    if( spawnDetached( QStringList() << "--continue" ) )
        setStatus( qtr( "Continuing via playr…" ) );
}

void PlayrSearchDialog::doHistoryPlay()
{
    const int row = historyList->currentRow();
    if( row < 0 || row >= historyEntries.size() )
    {
        setStatus( qtr( "Select a history entry first, then press Play history." ) );
        return;
    }
    const PlayrHistoryEntry entry = historyEntries[row];
    QStringList args;
    if( entry.kind == "episode" && entry.hasSeason && entry.hasEpisode )
        args << "find" << entry.title
             << "--season" << QString::number( entry.season )
             << "--episode" << QString::number( entry.episode );
    else
        args << entry.title;
    if( spawnDetached( args ) )
        setStatus( qtr( "Playing \"%1\" via playr…" ).arg( entry.title ) );
}

void PlayrSearchDialog::onHistoryActivated( QListWidgetItem *item )
{
    Q_UNUSED( item );
    doHistoryPlay();
}
