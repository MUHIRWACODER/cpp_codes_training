
#include <iostream>
#include <vector>
#include <iomanip>
#include <unistd.h>
#include <cstdlib>
using namespace std;

int main() {

    int n, frameSize;

    cout << "Enter number of pages: ";
    cin >> n;

    if (n <= 0) {
        cout << "Invalid number of pages!" << endl;
        return 0;
    }

    vector<int> pages(n);

    cout << "Enter page reference sequence: ";
    for (int i = 0; i < n; i++) {
        cin >> pages[i];
    }

    cout << "Enter number of frames: ";
    cin >> frameSize;

    if (frameSize <= 0) {
        cout << "Invalid frame size!" << endl;
        return 0;
    }

    vector<int> frames;
    vector<vector<int> > history;
    vector<char> result;

    int pointer = 0;
    int hits = 0;
    int faults = 0;

    // FIFO simulation
    for (int i = 0; i < n; i++) {

        int page = pages[i];
        bool found = false;

        // Check if page already exists
        for (int j = 0; j < frames.size(); j++) {

            if (frames[j] == page) {
                found = true;
                break;
            }
        }

        if (found) {

            hits++;
            result.push_back('H');

        }
        else {

            faults++;
            result.push_back('F');

            if (frames.size() < frameSize) {

                frames.push_back(page);

            }
            else {

                frames[pointer] = page;

                pointer = (pointer + 1) % frameSize;
            }
        }

        // Save current frame state
        history.push_back(frames);
    }

    // Display table progressively
    for (int i = 0; i < n; i++) {

        system("clear");

        cout << "\n       FIFO PAGE REPLACEMENT\n\n";

        cout << setw(10) << "Frame";

        for (int j = 0; j <= i; j++) {
            cout << setw(6) << pages[j];
        }

        cout << "\n";

        cout << "----------------------------------------------\n";

        for (int j = 0; j < frameSize; j++) {

            cout << setw(10) << j + 1;

            for (int k = 0; k <= i; k++) {

                if (j < history[k].size())
                    cout << setw(6) << history[k][j];
                else
                    cout << setw(6) << "-";
            }

            cout << endl;
        }

        cout << "----------------------------------------------\n";

        cout << setw(10) << "H/F";

        for (int j = 0; j <= i; j++) {
            cout << setw(6) << result[j];
        }

        cout << "\n\n";

        cout << "Pages processed: " << i + 1 << " / " << n << endl;

        if (i < n - 1) {
            sleep(1);
        }
    }

    cout << "\n========== FINAL RESULTS ==========\n";
    cout << "Total Hits: " << hits << endl;
    cout << "Total Page Faults: " << faults << endl;

    return 0;
}

