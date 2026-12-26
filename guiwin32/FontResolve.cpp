// FontResolve.cpp
#include "FontResolve.h"

#include <windows.h>
#include <dwrite.h>
#include <wil/com.h>

#include <vector>

#include <PlatformFont.h>  // common

#include "Helpers.h"

namespace
{

/// The shared DWrite factory. DWRITE_FACTORY_TYPE_SHARED hands back the same object every
/// call, so this costs one creation per process however many callers there are -- which is
/// the point of resolving through one function rather than one per dialog.
[[nodiscard]] IDWriteFactory* sharedFactory()
{
  static const wil::com_ptr<IDWriteFactory> factory{[]
  {
    wil::com_ptr<IDWriteFactory> created;
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(created.put()));
    return created;
  }()};
  return factory.get();
}

[[nodiscard]] bool hasFamily(IDWriteFontCollection* collection, const std::string& family)
{
  UINT32 index{0};
  BOOL exists{FALSE};
  return SUCCEEDED(collection->FindFamilyName(fview::m2w(family).c_str(), &index, &exists))
         && exists;
}

}  // namespace

std::string resolveFontFamily(const std::string& configured)
{
  // A configured family is returned UNCHANGED, unchecked. It came from the system's own
  // font dialog, and the check that used to be here asked the wrong system: ChooseFontW
  // hands back a GDI FACE name ("Copperplate Gothic Light") while
  // IDWriteFontCollection::FindFamilyName wants a DirectWrite FAMILY name ("Copperplate
  // Gothic"), so a perfectly good choice was reported as missing and the summary answered
  // "Consolas" while the preview -- GDI, which accepts the face name -- printed the font
  // the user actually picked. Only the chain is checked, because those names are ours.
  if (!configured.empty())
  {
    return configured;
  }

  const auto candidates{fview::style::defaultFontFamilyChain()};

  IDWriteFactory* factory{sharedFactory()};
  if (factory == nullptr)
  {
    return candidates.empty() ? std::string{} : candidates.front();
  }

  wil::com_ptr<IDWriteFontCollection> collection;
  if (FAILED(factory->GetSystemFontCollection(collection.put())) || !collection)
  {
    return candidates.empty() ? std::string{} : candidates.front();
  }

  for (const std::string& family : candidates)
  {
    if (hasFamily(collection.get(), family))
    {
      return family;
    }
  }

  // Nothing in the chain is installed. Name the first candidate anyway: DirectWrite and
  // GDI both substitute for an unknown family, and a name is more use to the caller --
  // and to whoever reads the log -- than an empty string.
  return candidates.empty() ? std::string{} : candidates.front();
}

std::string drawnFontFamily(const std::string& configured)
{
  if (configured.empty())
  {
    return resolveFontFamily(configured);
  }

  wil::com_ptr<IDWriteFontCollection> collection;
  IDWriteFactory* factory{sharedFactory()};
  if (factory == nullptr || FAILED(factory->GetSystemFontCollection(collection.put()))
      || !collection || hasFamily(collection.get(), configured))
  {
    return configured;
  }

  return resolveFontFamily("");
}

std::string familyFromLogFont(const LOGFONTW& logFont)
{
  const std::string face{fview::w2m(std::wstring{logFont.lfFaceName})};

  IDWriteFactory* factory{sharedFactory()};
  if (factory == nullptr)
  {
    return face;
  }

  wil::com_ptr<IDWriteGdiInterop> interop;
  if (FAILED(factory->GetGdiInterop(interop.put())) || !interop)
  {
    return face;
  }

  wil::com_ptr<IDWriteFont> font;
  if (FAILED(interop->CreateFontFromLOGFONT(&logFont, font.put())) || !font)
  {
    return face;
  }

  wil::com_ptr<IDWriteFontFamily> family;
  if (FAILED(font->GetFontFamily(family.put())) || !family)
  {
    return face;
  }

  wil::com_ptr<IDWriteLocalizedStrings> names;
  if (FAILED(family->GetFamilyNames(names.put())) || !names)
  {
    return face;
  }

  // Index 0 rather than a locale hunt: the family name is what the model stores and what
  // FindFamilyName matches, and DirectWrite keeps the invariant name first.
  UINT32 length{0};
  if (FAILED(names->GetStringLength(0, &length)) || length == 0)
  {
    return face;
  }

  std::wstring name(static_cast<size_t>(length) + 1, L' ');
  if (FAILED(names->GetString(0, name.data(), length + 1)))
  {
    return face;
  }
  name.resize(length);
  return name.empty() ? face : fview::w2m(name);
}
