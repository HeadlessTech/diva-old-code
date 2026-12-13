// display.h - the screen, as in All_in_One: one framebuffer holding only the
// logo and the message image (about 58 KB of heap), and an image is drawn
// only when it changes. The display_*.h/.cpp files are All_in_One's
// (tools/check-shared.sh keeps them identical).
#pragma once

#include "display_CompositeGraphics.h"
#include "display_Image.h"
#include "display_CompositeColorOutput.h"

#include "i_HeadlessLogo.h"
#include "i_Welcome.h"
#include "i_CashOnly.h"  // "Welcome / Please Push The Button": the idle screen
#include "i_Dispensing.h"
#include "i_CollectProduct.h"
#include "i_Refill.h"
#include "i_SomethingWentWrong.h"
#include "i_TimeOut.h"
#include "i_SyncComplete.h"
#if HAS_CASH
#include "i_InsertTenTaka.h"
#include "i_NoteProcessing.h"
#include "i_NoteAccepted.h"
#endif
#if HAS_RFID
#include "i_HoldRfid.h"
#endif

CompositeGraphics graphics(CompositeColorOutput::XRES, CompositeColorOutput::YRES);
CompositeColorOutput composite(CompositeColorOutput::NTSC);

// Screen layout on the 336x240 frame. Only these two areas are ever drawn.
constexpr int LOGO_X = 60, LOGO_Y = 40;     // Headless logo, drawn once at boot
constexpr int IMAGE_X = 90, IMAGE_Y = 100;  // the current message image
constexpr unsigned int IMAGE_WIDTH = 168, IMAGE_HEIGHT = 124;

// Declares a message image and checks its size at build time: every image
// is drawn over the previous one, so all must be exactly 168x124.
#define DIVA_IMAGE(var, ns)                                                   \
  static_assert(ns::xres == IMAGE_WIDTH && ns::yres == IMAGE_HEIGHT,          \
                #ns " must be 168x124 pixels like every other screen image"); \
  Image<CompositeGraphics> var(ns::xres, ns::yres, ns::pixels)

Image<CompositeGraphics> logo_image(HeadlessLogo::xres, HeadlessLogo::yres, HeadlessLogo::pixels);

DIVA_IMAGE(welcome_t, Welcome);
DIVA_IMAGE(pushButton_t, CashOnly);
DIVA_IMAGE(dispensing_t, Dispensing);
DIVA_IMAGE(collectProduct_t, CollectProduct);
DIVA_IMAGE(refill_t, Refill);
DIVA_IMAGE(somethingWentWrong_t, SomethingWentWrong);
DIVA_IMAGE(timeOut_t, TimeOut);
DIVA_IMAGE(restocked_t, SyncComplete);
#if HAS_CASH
DIVA_IMAGE(insertTenTaka_t, InsertTenTaka);
DIVA_IMAGE(noteProcessing_t, NoteProcessing);
DIVA_IMAGE(noteAccepted_t, NoteAccepted);
#endif
#if HAS_RFID
DIVA_IMAGE(holdRfid_t, HoldRFID);
#endif

bool screenRowIsDrawn(int y) {
  return (y >= LOGO_Y && y < LOGO_Y + (int)HeadlessLogo::yres) ||
         (y >= IMAGE_Y && y < IMAGE_Y + (int)IMAGE_HEIGHT);
}

// Call once in setup(), before the first showImage().
void displayInit() {
  composite.init();  // starts the video signal; shows nothing until frame is set
  graphics.init(screenRowIsDrawn);
  logo_image.draw(graphics, LOGO_X, LOGO_Y);  // never changes
  composite.sendFrameHalfResolution(&graphics.frame);
}

static const unsigned char* shownImagePixels = nullptr;

// Shows img in the message area. It is drawn only when the picture changes
// (about 1 ms), so calling this on every loop pass costs nothing.
void showImage(Image<CompositeGraphics>& img) {
  if (img.pixels == shownImagePixels) return;
  img.draw(graphics, IMAGE_X, IMAGE_Y);
  shownImagePixels = img.pixels;
}
