# Elatec TWN3 and TWN4 readers

These readers are used through a serial port, or a virtual one with USB. For a TWN4 with the
PC/SC firmware, use the PC/SC plugin instead.

## Protocols

Set the protocol of the reader with `ElatecReaderUnitConfiguration::setProtocol()`, or with
`protocol` in `ElatecReaderUnit.config`:

| Protocol | `protocol` | Reader |
|---|---|---|
| `EP_TWN4_SIMPLE` (default) | `TWN4Simple` | TWN4 with the Simple Protocol firmware ("PRS") |
| `EP_TWN4_STANDARD` | `TWN4Standard` | TWN4 with the standard firmware ("STD"), as a virtual COM port or RS-232 |
| `EP_TWN3` | `TWN3` | TWN3 in transparent mode |

```cpp
auto unit = std::make_shared<ElatecReaderUnit>();
unit->getElatecConfiguration()->setProtocol(EP_TWN3);
```

**TWN3 users:** TWN3 was the only protocol of the previous versions. It must now be selected, as
above. Nothing else changes.

The detection of the COM port only looks for a reader with the selected protocol. It is not
available with the standard firmware, which doesn't answer to commands: set the port.

## TWN4 with the Simple Protocol

The messages are in ASCII without CRC by default, at 9600 bauds. This must be the same as in the
firmware: see `setBinaryFrames()`, `setUseCRC()` and `setPortBaudRate()` of the data transport.
`setTagTypes()` chooses the card technologies to look for.

| Card | Support |
|---|---|
| MIFARE Classic 1K, 4K, Mini | Identifier, and memory with keys in the computer |
| DESFire, EV1, EV2, EV3, DUOX, ISO 7816 | Identifier, and the commands of the PC/SC readers. A command or an answer has 255 bytes at most. |
| LEGIC Prime | Identifier. With a LEGIC model, `LegicCommands::transceive()` exchanges commands with the LEGIC chip. The segment functions are not implemented. |
| MIFARE Ultralight, HID Prox, EM4102, Indala, ISO 15693, FeliCa, Topaz | Identifier |
| Others, such as MIFARE Plus in security level 1 or Deister | Identifier. The card may be seen as a generic one, or as a MIFARE Classic. |

LEGIC Advant cards are not recognized automatically: use `setCardType("LegicAdvant")`.

## TWN4 with the standard firmware

The reader sends the identifier of each card, and nothing else. The library needs to know how it is
written: `setIdentifierFormat()` (hexadecimal by default), `setPrefix()` and `setSuffix()` (a
carriage return by default). In decimal, the zeros at the beginning are lost.

- The type of the card is unknown: set it with `setCardType()` or `cardType` in
  `ElatecReaderUnit.config`.
- The removal of a card is not reported: the card is considered as removed when its identifier was
  not received again for 2 seconds, see `setRemovalTimeout()`.

## TWN3

Identifier only. Set the type of the cards with `setCardType()` or `cardType` in
`ElatecReaderUnit.config`.
