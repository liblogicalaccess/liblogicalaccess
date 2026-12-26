#pragma once

#include <vector>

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

/**
 * Add P-256 private keys whose CKA_ID are:
 *   - {0x01, 0x02}, as the AES key. Its public key is another object.
 *   - {0x03}: its public key is an attribute, without its ASN.1 encoding.
 *   - {0x04}: without public key.
 *   - {0x05}: with the public key of the first one.
 */
void fakePKCS11AddP256Keys(const std::vector<unsigned char> &publicKey,
                           const std::vector<unsigned char> &privateKey);
void fakePKCS11RemoveP256Keys();

/// Close all sessions, as when the token is disconnected.
void fakePKCS11LoseSessions();

/// End the login, but keep the sessions.
void fakePKCS11LoseLogin();

/// Make the current handle of the key invalid.
void fakePKCS11ChangeKeyHandle();
