#define NOMINMAX
#include <windows.h>
#include <winscard.h>
#include <iostream>
#include <iomanip>
#include <string>
#include <limits>

// Link with Winscard.lib for PC/SC API functions
#pragma comment(lib, "Winscard.lib")

using namespace std;

// ============================================================
// 1. SmartCardContext - establishes / releases the PC/SC context
// ============================================================
class SmartCardContext
{
private:
    SCARDCONTEXT hContext;
    bool established;

public:
    SmartCardContext() : hContext(0), established(false) {}

    bool establish()
    {
        LONG result = SCardEstablishContext(SCARD_SCOPE_USER, NULL, NULL, &hContext);
        if (result != SCARD_S_SUCCESS)
        {
            cout << "Failed to Establish Smart Card Reader Context: " << result << endl;
            return false;
        }
        established = true;
        return true;
    }

    SCARDCONTEXT handle() const { return hContext; }

    void release()
    {
        if (established)
        {
            SCardReleaseContext(hContext);	// Release the context with the smart card resource manager
            established = false;
        }
    }
};

// ============================================================
// 2. ReaderConnection - finds the reader, connects to the card
// ============================================================
class ReaderConnection
{
private:
    LPSTR mszReaders;            // reader list allocated by the PC/SC (SCARD_AUTOALLOCATE)
    string readerName;
    SCARDHANDLE hCard;
    DWORD activeProtocol;
    LPCSCARD_IO_REQUEST pci;
    bool connected;

public:
    ReaderConnection() : mszReaders(NULL), hCard(0), activeProtocol(0), pci(NULL), connected(false) {}

    bool findReader(SCARDCONTEXT hContext)
    {
        DWORD dwReaders = SCARD_AUTOALLOCATE;
        LONG result = SCardListReadersA(hContext, NULL, (LPSTR)&mszReaders, &dwReaders);

        if (result != SCARD_S_SUCCESS)
        {
            cout << "No Smart Card Readers Found: " << result << endl;
            mszReaders = NULL;
            return false;
        }

        char* pReader = mszReaders;
        while (*pReader != '\0')
        {
            string currentReader(pReader);
            cout << "Found the Reader: " << currentReader << endl;

            if (currentReader.find("ACR122") != string::npos || currentReader.find("ACS") != string::npos)
            {
                readerName = currentReader;
            }
            pReader += currentReader.length() + 1;
        }

        if (readerName.empty())
        {
            cout << "ACR122 Reader not found in the list" << endl;
            return false;
        }

        cout << endl << "[+] Successfully Detected Reader(s): " << readerName << endl;
        return true;
    }

    bool connect(SCARDCONTEXT hContext)
    {
        LONG result = SCardConnectA(hContext, readerName.c_str(), SCARD_SHARE_SHARED,
                                    SCARD_PROTOCOL_T0 | SCARD_PROTOCOL_T1, &hCard, &activeProtocol);

        if (result != SCARD_S_SUCCESS)
        {
            cout << "[-] Failed to Connect to Smart Card or Place a Card on the Reader: " << result << endl;
            return false;
        }

        if (activeProtocol == SCARD_PROTOCOL_T0)
        {
            pci = SCARD_PCI_T0;
        }
        else if (activeProtocol == SCARD_PROTOCOL_T1)
        {
            pci = SCARD_PCI_T1;
        }
        else
        {
            cout << "[-] Unknown active protocol: " << activeProtocol << endl;
            SCardDisconnect(hCard, SCARD_LEAVE_CARD);
            return false;
        }

        connected = true;
        cout << "[+] Successfully Connected to Smart Card." << endl;
        return true;
    }

    // Send an APDU and get the response. Returns true only if SW1 == 0x90.
    bool transmit(const BYTE* apdu, DWORD apduLen, BYTE* recvBuffer, DWORD& recvLen) const
    {
        LONG result = SCardTransmit(hCard, pci, apdu, apduLen, NULL, recvBuffer, &recvLen);
        return (result == SCARD_S_SUCCESS && recvLen >= 2 && recvBuffer[recvLen - 2] == 0x90);
    }

    void disconnect()
    {
        if (connected)
        {
            SCardDisconnect(hCard, SCARD_LEAVE_CARD);	// Disconnect without resetting the card
            connected = false;
        }
    }

    void freeReaderList(SCARDCONTEXT hContext)
    {
        if (mszReaders != NULL)
        {
            SCardFreeMemory(hContext, mszReaders);	// Free memory allocated for the reader list
            mszReaders = NULL;
        }
    }
};

// ============================================================
// Base class for card operations: shared "read block 4" helper
// ============================================================
class CardOperation
{
protected:
    static const BYTE BLOCK = 0x04;

    // Reads the 4 bytes at block 4 into out[4]. Returns false if the read fails.
    bool readBlock(const ReaderConnection& conn, BYTE out[4], bool& hasData) const
    {
        BYTE cmd[] = { 0xFF, 0xB0, 0x00, BLOCK, 0x04 };
        BYTE recv[258];
        DWORD recvLen = sizeof(recv);

        if (!conn.transmit(cmd, sizeof(cmd), recv, recvLen))
        {
            return false;
        }

        DWORD dataLen = recvLen - 2;
        if (dataLen > 4)
        {
            dataLen = 4;
        }

        hasData = false;
        for (int i = 0; i < 4; i++)
        {
            out[i] = (i < (int)dataLen) ? recv[i] : 0x00;
            if (out[i] != 0x00)
            {
                hasData = true;
            }
        }
        return true;
    }

    // Prints the non-zero bytes as characters
    static void printChars(const BYTE data[4])
    {
        for (int i = 0; i < 4; i++)
        {
            if (data[i] != 0x00)
            {
                cout << (char)data[i];
            }
        }
    }
};

// ============================================================
// 3. ReadCard - prints the UID and the 4 bytes at block 4
// ============================================================
class ReadCard : public CardOperation
{
public:
    void execute(const ReaderConnection& conn) const
    {
        // Part 1: UID
        BYTE uidCmd[] = { 0xFF, 0xCA, 0x00, 0x00, 0x00 };
        BYTE recv[258];
        DWORD recvLen = sizeof(recv);

        if (conn.transmit(uidCmd, sizeof(uidCmd), recv, recvLen))
        {
            cout << "[+] Successfully Read Card UID: ";
            for (DWORD i = 0; i < recvLen - 2; i++)
            {
                cout << hex << uppercase << setfill('0') << setw(2) << (int)recv[i] << " ";
            }
            cout << dec << endl;
        }
        else
        {
            cout << "[-] Failed to Read Card UID" << endl;
        }

        // Part 2: data at block 4
        BYTE data[4];
        bool hasData = false;

        if (!readBlock(conn, data, hasData))
        {
            cout << "[-] Failed to read data from the card." << endl;
            return;
        }

        if (hasData)
        {
            cout << "[+] Written on the card: ";
            printChars(data);
            cout << endl;
        }
        else
        {
            cout << "[-] Nothing written on the card." << endl;
        }
    }
};

// ============================================================
// 4. WriteCard - writes up to 4 characters (from console) to block 4
// ============================================================
class WriteCard : public CardOperation
{
public:
    // The text is accepted by the ConsoleMenu and passed in here
    void execute(const ReaderConnection& conn, const string& text) const
    {
        BYTE cmd[] = { 0xFF, 0xD6, 0x00, BLOCK, 0x04, 0x00, 0x00, 0x00, 0x00 };

        for (int i = 0; i < 4; i++)
        {
            cmd[5 + i] = (i < (int)text.length()) ? (BYTE)text[i] : 0x00;
        }

        BYTE recv[258];
        DWORD recvLen = sizeof(recv);

        if (conn.transmit(cmd, sizeof(cmd), recv, recvLen))
        {
            cout << "[+] Successfully Wrote to the Card: " << text << endl;
        }
        else
        {
            cout << "[-] Failed to write to the card." << endl;
        }
    }
};

// ============================================================
// 5. DeleteCard - formats block 4 (writes zeros) if data exists
// ============================================================
class DeleteCard : public CardOperation
{
public:
    void execute(const ReaderConnection& conn) const
    {
        BYTE stored[4];
        bool hasData = false;

        if (!readBlock(conn, stored, hasData))
        {
            cout << "[-] Failed to read data from the card." << endl;
            return;
        }

        if (!hasData)
        {
            cout << "[-] Nothing written on the card." << endl;
            return;
        }

        BYTE cmd[] = { 0xFF, 0xD6, 0x00, BLOCK, 0x04, 0x00, 0x00, 0x00, 0x00 };
        BYTE recv[258];
        DWORD recvLen = sizeof(recv);

        if (conn.transmit(cmd, sizeof(cmd), recv, recvLen))
        {
            cout << "[+] Successfully Deleted \"";
            printChars(stored);
            cout << "\" from the Card" << endl;
        }
        else
        {
            cout << "[-] Failed to delete from the card." << endl;
        }
    }
};

// ============================================================
// 6. ConsoleMenu - all console input / output for the menu
// ============================================================
class ConsoleMenu
{
public:
    enum Choice { READ = 1, WRITE = 2, DELETE_DATA = 3, EXIT = 4, INVALID = 0 };

    Choice show() const
    {
        int choice = 0;

        cout << endl;
        cout << "1. Read" << endl;
        cout << "2. Write" << endl;
        cout << "3. Delete" << endl;
        cout << "4. Exit" << endl;
        cout << "Select: ";

        if (!(cin >> choice))
        {
            cin.clear();
            cin.ignore((numeric_limits<streamsize>::max)(), '\n');
            return INVALID;
        }

        // discard the rest of the line so getline works later
        cin.ignore((numeric_limits<streamsize>::max)(), '\n');

        if (choice < READ || choice > EXIT)
        {
            return INVALID;
        }
        return (Choice)choice;
    }

    // Keeps asking until the user types 1 to 4 characters
    string askTextToWrite() const
    {
        string text;

        while (true)
        {
            cout << "Enter up to 4 characters to write: ";
            getline(cin, text);

            if (text.length() > 4)
            {
                cout << "Input is longer than 4 characters. Try again." << endl;
                continue;
            }
            if (text.empty())
            {
                cout << "Input cannot be empty. Try again." << endl;
                continue;
            }
            return text;
        }
    }

    void showInvalid() const
    {
        cout << "Invalid selection. Please enter 1-4." << endl;
    }
};

// ============================================================
// 7. ResourceCleaner - frees everything that was allocated
// ============================================================
class ResourceCleaner
{
public:
    static void freeAll(ReaderConnection& conn, SmartCardContext& context)
    {
        conn.disconnect();
        conn.freeReaderList(context.handle());
        context.release();
    }
};

// ============================================================
// main - calls the classes in logical order
// ============================================================
int main()
{
    SmartCardContext context;
    ReaderConnection reader;

    // Step 1: context
    if (!context.establish())
    {
        return 1;
    }

    // Step 2: find the reader
    if (!reader.findReader(context.handle()))
    {
        ResourceCleaner::freeAll(reader, context);
        return 1;
    }

    // Step 3: connect to the card
    if (!reader.connect(context.handle()))
    {
        ResourceCleaner::freeAll(reader, context);
        return 1;
    }

    // Step 4: menu loop
    ConsoleMenu menu;
    ReadCard readCard;
    WriteCard writeCard;
    DeleteCard deleteCard;
    bool running = true;

    while (running)
    {
        switch (menu.show())
        {
            case ConsoleMenu::READ:
                readCard.execute(reader);
                break;

            case ConsoleMenu::WRITE:
                writeCard.execute(reader, menu.askTextToWrite());
                break;

            case ConsoleMenu::DELETE_DATA:
                deleteCard.execute(reader);
                break;

            case ConsoleMenu::EXIT:
                running = false;
                break;

            default:
                menu.showInvalid();
                break;
        }
    }

    // Step 5: free everything
    ResourceCleaner::freeAll(reader, context);
    return 0;
}