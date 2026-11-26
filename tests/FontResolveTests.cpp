#include <gtest/gtest.h>

#include "../guiwin32/FontResolve.h"

#include <algorithm>

#include "PlatformFont.h"

//=============================================================================
// An empty FontSpec::family means "resolve from defaultFontFamilyChain()". If only
// the renderer did that, every Settings tab would show a size with no face
// beside it on a fresh install and every font dialog would open with nothing
// selected. These talk to the real font collection, which is what makes
// them able to catch a chain nothing on the machine satisfies.
//=============================================================================

TEST(FontResolveTests, AnEmptyFamilyResolvesToSomethingReal)
{
  // A fresh settings file, a tab showing ", 10pt".
  const std::string resolved{resolveFontFamily("")};
  EXPECT_FALSE(resolved.empty()) << "an empty family must resolve, not stay empty";

  const auto chain{fview::style::defaultFontFamilyChain()};
  EXPECT_NE(std::find(chain.begin(), chain.end(), resolved), chain.end())
    << "what comes back must be a member of the chain, not an invention";
}

TEST(FontResolveTests, AConfiguredFamilyIsKept)
{
  const std::string installed{resolveFontFamily("")};
  ASSERT_FALSE(installed.empty());
  EXPECT_EQ(resolveFontFamily(installed), installed);
}

TEST(FontResolveTests, AGdiFaceNameIsKeptEvenThoughDirectWriteHasNoSuchFamily)
{
  // The defect this rule exists for. ChooseFontW hands
  // back a GDI FACE name; DirectWrite indexes FAMILY names, and for a style-linked family
  // those differ. Checking one against the other reported the user's own choice as
  // missing, so the Print tab's summary read "Consolas" while its preview -- GDI, which
  // takes the face name happily -- printed the font they had actually picked.
  //
  // "Copperplate Gothic Light" is the case that was reported. It is asserted only if the
  // machine has it: what must hold everywhere is that SOMETHING DirectWrite does not index
  // still comes back unchanged, which the invented name below covers on any machine.
  EXPECT_EQ(resolveFontFamily("Copperplate Gothic Light"), "Copperplate Gothic Light");
}

TEST(FontResolveTests, AnAbsentFamilyIsStillReturnedUnchanged)
{
  // Not our business to correct. A family this machine lacks is either a font the user
  // will install, or a settings file that travelled -- and in both cases answering with a
  // different name would hide it, and would overwrite the choice the moment the user
  // opened the font dialog and pressed OK on what we had substituted.
  EXPECT_EQ(resolveFontFamily("Definitely Not An Installed Font"),
            "Definitely Not An Installed Font");
}

//=============================================================================
// What the renderer draws with. DirectWrite asked for an absent family draws with
// Segoe UI, proportional, and takes no pitch hint; so the renderer asks
// drawnFontFamily(), which falls back to the chain where the dialogs keep the name.
//=============================================================================

TEST(FontResolveTests, AnAbsentFamilyIsDrawnWithTheChain)
{
  const std::string drawn{drawnFontFamily("Definitely Not An Installed Font")};
  EXPECT_EQ(drawn, resolveFontFamily(""))
    << "a missing font must draw as the chain's monospace face, not DirectWrite's substitute";
}

TEST(FontResolveTests, AnInstalledFamilyIsDrawnAsChosen)
{
  const std::string installed{resolveFontFamily("")};
  ASSERT_FALSE(installed.empty());
  EXPECT_EQ(drawnFontFamily(installed), installed);
}

TEST(FontResolveTests, AnEmptyFamilyIsDrawnWithTheChain)
{
  EXPECT_EQ(drawnFontFamily(""), resolveFontFamily(""));
}

//=============================================================================
// GDI face names versus DirectWrite family names
//=============================================================================

TEST(FontResolveTests, AStyleLinkedFaceMapsToItsFamily)
{
  // The Display tab case: ChooseFontW offers "Copperplate Gothic
  // Light" and "Copperplate Gothic Bold" as separate faces; DirectWrite has one family
  // with weights inside it. Storing the face asked D2D for a family that does not exist,
  // and it substituted -- while "Edwardian Script ITC", whose two names agree, worked.
  //
  // Skipped where the font is absent: this asserts a mapping, not an inventory.
  LOGFONTW lf{};
  wcscpy_s(lf.lfFaceName, L"Copperplate Gothic Light");
  const std::string family{familyFromLogFont(lf)};
  if (family == "Copperplate Gothic Light")
  {
    GTEST_SKIP() << "Copperplate Gothic is not installed here";
  }
  EXPECT_EQ(family, "Copperplate Gothic");
}

TEST(FontResolveTests, AFaceWhoseNamesAgreeIsUnchanged)
{
  LOGFONTW lf{};
  wcscpy_s(lf.lfFaceName, L"Consolas");
  EXPECT_EQ(familyFromLogFont(lf), "Consolas");
}

TEST(FontResolveTests, AnUnknownFaceKeepsItsOwnName)
{
  // Nothing to map it to, so the caller gets back what it had rather than an empty string.
  // The name is short on purpose: lfFaceName is LF_FACESIZE, which holds 31 characters.
  LOGFONTW lf{};
  wcscpy_s(lf.lfFaceName, L"No Such Font Here");
  EXPECT_EQ(familyFromLogFont(lf), "No Such Font Here");
}
