#pragma once

/**
 * Lets the tests observe and disturb the fakepkcs11 library.
 */

struct FakePKCS11Counters
{
    int openSessions   = 0; // Not affected by a reset.
    int sessionsOpened = 0;
    int loginAttempts  = 0; // Without the ones made while already logged in.
    int keySearches    = 0;
};

FakePKCS11Counters fakePKCS11Counters();
void fakePKCS11ResetCounters();

/// Close all sessions, as when the token is disconnected.
void fakePKCS11LoseSessions();

/// End the login, but keep the sessions.
void fakePKCS11LoseLogin();

/// Make the current handle of the key invalid.
void fakePKCS11ChangeKeyHandle();
