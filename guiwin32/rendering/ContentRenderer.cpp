#include "ContentRenderer.h"
#include "DpiScale.h"
#include "BookmarkStore.h"
#include <wil/result.h>
#include <spdlog/spdlog.h>

bool ContentRenderer::initialize()
{
  // Create D2D factory
  RETURN_IF_FAILED(D2D1CreateFactory(
    D2D1_FACTORY_TYPE_SINGLE_THREADED,
    &_d2dFactory));

  // Create DirectWrite factory
  RETURN_IF_FAILED(DWriteCreateFactory(
    DWRITE_FACTORY_TYPE_SHARED,
    __uuidof(IDWriteFactory),
    reinterpret_cast<IUnknown**>(&_writeFactory)));

  return true;
}

void ContentRenderer::createDeviceResources(DisplayStyle& style)
{
  RECT rect;
  GetClientRect(_hwnd, &rect);

  const D2D1_SIZE_U size{D2D1::SizeU(rect.right - rect.left, rect.bottom - rect.top)};

  _renderTarget.reset();
  const HRESULT hr{_d2dFactory->CreateHwndRenderTarget(
      D2D1::RenderTargetProperties(),
      D2D1::HwndRenderTargetProperties(_hwnd, size),
      &_renderTarget)};

  if (SUCCEEDED(hr))
  {
    style.createResources(*_renderTarget, *_writeFactory);
  }
}

void ContentRenderer::discardDeviceResources(DisplayStyle& style)
{
  style.discardResources();
  _renderTarget.reset();
}

void ContentRenderer::resize(int width, int height)
{
  if (_renderTarget)
  {
    _renderTarget->Resize(D2D1::SizeU(width, height));
  }
}

ContentRenderer::RenderResult ContentRenderer::render(
  VirtualScrollView& view, DisplayStyle& style,
  const SelectionState& selection,
  const fview::BookmarkStore& bookmarks,
  const std::vector<fview::MatchHighlight>& highlights)
{
  RenderResult result{};

  if (!_renderTarget || !style.isValid())
  {
    createDeviceResources(style);
  }

  if (_renderTarget && style.isValid())
  {
    // The window's DPI now, set where the target gets its surface: current after a scaling change or a monitor move, and after a target recreated
    // on device loss, with nothing stored in between.
    const auto dpi{static_cast<float>(DpiScale::of(_hwnd).dpi)};
    _renderTarget->SetDpi(dpi, dpi);
    _renderTarget->BeginDraw();
    _renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::White));

    result.more = view.render(*_renderTarget, style, selection, bookmarks, highlights);
    result.rendered = true;

    const HRESULT hr{_renderTarget->EndDraw()};
    if (hr == D2DERR_RECREATE_TARGET)
    {
      discardDeviceResources(style);
      result.deviceLost = true;
    }
  }

  return result;
}
