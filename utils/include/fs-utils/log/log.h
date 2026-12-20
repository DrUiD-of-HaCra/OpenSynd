/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2010, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#ifndef FREESYND_UTILS_LOG_H_
#define FREESYND_UTILS_LOG_H_

#include <cstdint>
#include <stdio.h>
#include <string>
#include <string_view>
#include <format>
#include <vector>
#include <filesystem>

// Categories filter verbose messages; warnings/errors always remain visible.
#define LOG( t, c, m, str ) { if (Log::canLog(t)) {Log::logHeader(t, c, m, "INFO"); Log::logMessage str;} }
#define FSERR( t, c, m, str ) { Log::logHeader(t, c, m, "ERROR"); Log::logMessage str; }
#define FSINFO( t, c, m, str ) { Log::logHeader(t, c, m, "INFO"); Log::logMessage str; }
#define FSWARN( t, c, m, str ) { Log::logHeader(t, c, m, "WARNING"); Log::logMessage str; }
#define FSASSET( t, c, m, str ) { if (Log::canLog(t)) {Log::logHeader(t, c, m, "ASSET"); Log::logMessage str;} }

//! A logger for displaying debug informations.
/*!
 * The logging system allows the application to write debug
 * informations to a file. There are different categories (called type) of
 * information which can be filtered through the mask value.<BR>
 * The logger must initialized by calling the initialize() method and
 * closed using the close() method.<BR>
 * The logger is available in both Debug and Release builds.
 * Here is an example of a call to the logger :<BR>
 * <code>
 * LOG(Log::k_FLG_GFX, "run", "run", ("Loading %d sprites from mfnt-0.dat", tabSize / 6))
 * </code>
 */
class Log {
 public:
    /*! This flag enables all types of logging.*/
    static const uint64_t k_FLG_ALL;
    /*! This flag disables logging.*/
    static const uint64_t k_FLG_NONE;
    /*! This flag enables logging of general info.*/
    static const uint64_t k_FLG_INFO;
    /*! This flag enables logging relatives to the UI.*/
    static const uint64_t k_FLG_UI;
    /*! This flag enables logging relatives to the graphic component.*/
    static const uint64_t k_FLG_GFX;
    /*! This flag enables logging relatives to memory.*/
    static const uint64_t k_FLG_MEM;
    /*! This flag enables logging relatives input-output events.*/
    static const uint64_t k_FLG_IO;
    /*! This flag enables logging relatives to the game IA.*/
    static const uint64_t k_FLG_GAME;
    /*! This flag enables logging relatives to the sound system.*/
    static const uint64_t k_FLG_SND;

    //! Existing files are copied to the first free .bak.N before truncation.
    //! Backup failure preserves the old file and leaves console logging active.
    //! Log initialization.
    static bool initialize(std::string mask, const char *filename);

    // Initialize logging on its first use.
    static void initializeOnce( );
    struct Line
    {
        uint64_t sequence;
        std::string text;
    };

    // Write a message to the enabled log destinations.
    static void write( std::string_view level, std::string_view component, std::string_view text );

    // Return recent entries from the in-memory log.
    static std::vector<Line> recent( );

    // Return recent log entries for the debug console.
    static std::vector<Line> consoleRecent( );

    // Return the sequence number of the latest log entry.
    static uint64_t latestSequence( );

    // Set the log categories included in output.
    static void setMask( const std::string& mask );

    // Return the log file path for display.
    static std::string pathText( const std::filesystem::path& path );

    //! Returns true if logging is enabled for the given type.
    static int canLog(uint64_t type);

    //! Prints the message header
    static void logHeader(uint64_t type, const char * comp, const char * method, const char * level);

    //! Prints the log message
    static void logMessage(const char * format, ...);

    //! Closes the logger
    static void close();

 private:

    //! Returns a readable representation of the given type.
    static const char * typeToStr(uint64_t type);
    //! Returns a log mask from parsing the input
    static uint64_t maskFromString(std::string mask);

    /*! The current logging mask. By default , ALL is set.*/
    static uint64_t logMask_;

};

namespace fs_utl {

class Error {
 public:
   
   /*!
    * Set an error message for later display.
    * The message is recorded as ERROR in Debug and Release.
    * @tparam ...Args 
    * @param type Type of log
    * @param comp The class where the error happened
    * @param method The method where the error happened
    * @param rt_fmt_str The format string
    * @param ...args The arguments
    */
   template<typename... Args>
   static void setError(uint64_t type, const char * comp, const char * method, std::string_view rt_fmt_str, Args&&... args) {
      errorMsg_.assign(std::vformat(rt_fmt_str, std::make_format_args(args...)));
      // Log the message
         Log::logHeader( type, comp, method, "ERROR" );
         Log::logMessage( "%s", errorMsg_.c_str( ) );
   }

   //! Return the last registered error
   static std::string getError() { return errorMsg_; }

private:
   //static void setErrorMessage(std::string msg);
   static std::string errorMsg_;
};
}

#endif  // FREESYND_UTILS_LOG_H_
