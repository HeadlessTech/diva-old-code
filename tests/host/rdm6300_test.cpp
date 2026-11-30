// Host test for the card reader library (All_in_One/src/Rdm6300) with the
// Diva patch from tools/vendor-libraries.sh: a new card counts only once two
// packets in a row carry it, so a single bad packet that still passes the
// checksum is ignored (seen once on the board: 12726437 read as 12726272).
//
// Run with tools/test-host.sh.
#include <cstdio>
#include <deque>

static unsigned long fakeNow = 1000;
unsigned long millis() { return fakeNow; }

#define ARDUINO_ARCH_ESP32 1  // the library's ESP32 code, as on the board
#include "../../All_in_One/src/Rdm6300/rdm6300.cpp"

static int passed = 0, failed = 0;
#define CHECK(cond, what)                                   \
  do {                                                      \
    if (cond) {                                             \
      passed++;                                             \
      std::printf("  PASS  %s\n", what);                    \
    } else {                                                \
      failed++;                                             \
      std::printf("  FAIL  %s  (%s:%d)\n", what, __FILE__, __LINE__); \
    }                                                       \
  } while (0)

// The reader's serial line: what the RDM6300 has sent and is still unread.
struct FakeLine : Stream {
  std::deque<char> data;
  int available() override { return static_cast<int>(data.size()); }
  int peek() override { return data.empty() ? -1 : static_cast<unsigned char>(data.front()); }
  int read() override {
    int c = peek();
    if (!data.empty()) data.pop_front();
    return c;
  }
  size_t readBytes(char* buffer, size_t length) override {
    size_t n = 0;
    while (n < length && !data.empty()) {
      buffer[n++] = data.front();
      data.pop_front();
    }
    return n;
  }
};

// One RDM6300 packet: 0x02, version and card as hex, XOR checksum, 0x03.
static void send(FakeLine& line, uint32_t card, bool goodChecksum = true) {
  const uint8_t version = 0x01;
  uint8_t checksum = version;
  for (int shift = 0; shift < 32; shift += 8) checksum ^= (card >> shift) & 0xFF;
  if (!goodChecksum) checksum ^= 0x5A;
  char hex[13];
  std::snprintf(hex, sizeof hex, "%02X%08X%02X", version, static_cast<unsigned>(card), checksum);
  line.data.push_back(0x02);
  for (const char* p = hex; *p; p++) line.data.push_back(*p);
  line.data.push_back(0x03);
}

// The sketch's main loop: one packet arrives (about every 65 ms), one read.
static uint32_t tap(Rdm6300& reader, FakeLine& line, uint32_t card, bool goodChecksum = true) {
  send(line, card, goodChecksum);
  fakeNow += 65;
  return reader.get_new_tag_id();
}

static constexpr uint32_t CARD = 12726437;  // 0xC22FA5, the test card
static constexpr uint32_t MISREAD = 12726272;  // 0xC22F00, as read once
static constexpr uint32_t OTHER = 3141592;

int main() {
  std::printf("== card reader: two packets in a row\n");
  {
    FakeLine line;
    Rdm6300 reader;
    reader.begin(&line);
    reader.set_tag_timeout(5000);  // as the sketch sets it
    CHECK(tap(reader, line, CARD) == 0, "one packet alone is not a card yet");
    CHECK(tap(reader, line, CARD) == CARD, "the second packet in a row gives the card");
    CHECK(tap(reader, line, CARD) == 0, "a card held near is reported once");
    CHECK(tap(reader, line, MISREAD) == 0, "a single bad packet is ignored");
    CHECK(reader.get_tag_id() == CARD, "and the card being read stays the same");
    CHECK(tap(reader, line, CARD) == 0, "the held card is still not reported again");
  }
  {
    FakeLine line;
    Rdm6300 reader;
    reader.begin(&line);
    reader.set_tag_timeout(5000);
    CHECK(tap(reader, line, MISREAD) == 0, "a bad first packet is ignored");
    CHECK(tap(reader, line, CARD) == 0, "then the real card needs its second packet");
    CHECK(tap(reader, line, CARD) == CARD, "and is reported, never the bad number");
    CHECK(tap(reader, line, OTHER) == 0 && tap(reader, line, OTHER) == OTHER,
          "another card right after is reported after two packets");
  }
  {
    FakeLine line;
    Rdm6300 reader;
    reader.begin(&line);
    reader.set_tag_timeout(5000);
    CHECK(tap(reader, line, CARD, false) == 0 && tap(reader, line, CARD, false) == 0,
          "packets with a wrong checksum are never a card");
    CHECK(tap(reader, line, CARD) == 0 && tap(reader, line, CARD) == CARD,
          "good packets after them are");
    fakeNow += 6000;  // card taken away for longer than the tag timeout
    CHECK(reader.get_new_tag_id() == 0 && reader.get_tag_id() == 0, "the card is gone after the timeout");
    CHECK(tap(reader, line, CARD) == 0 && tap(reader, line, CARD) == CARD,
          "tapped again later, it is reported again");
  }

  std::printf("\npassed: %d  failed: %d\n", passed, failed);
  return failed ? 1 : 0;
}
