#include "RenderHandler.h"

using namespace WallpaperEngine::WebBrowser::CEF;

RenderHandler::RenderHandler (WallpaperEngine::Render::Wallpapers::CWeb* webdata) : m_webdata (webdata) { }

// Required by CEF
void RenderHandler::GetViewRect (CefRefPtr<CefBrowser> browser, CefRect& rect) {
    rect = CefRect (0, 0, this->m_webdata->getWidth (), this->m_webdata->getHeight ());
}

// Will be executed in CEF message loop
void RenderHandler::OnPaint (
    CefRefPtr<CefBrowser> browser, PaintElementType type, const RectList& dirtyRects, const void* buffer,
    const int width, const int height
) {
    // popups (e.g. open <select> lists) come with their own small buffer; drawing it over the page would break it.
    // A paint from before a resize doesn't fit the texture; the full repaint after the resize follows.
    if (type != PET_VIEW || width != this->getWidth () || height != this->getHeight ()) {
	return;
    }

    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, this->texture ());
    // upload only what changed, straight out of the full page buffer
    glPixelStorei (GL_UNPACK_ROW_LENGTH, width);
    for (const auto& rect : dirtyRects) {
	glPixelStorei (GL_UNPACK_SKIP_PIXELS, rect.x);
	glPixelStorei (GL_UNPACK_SKIP_ROWS, rect.y);
	glTexSubImage2D (
	    GL_TEXTURE_2D, 0, rect.x, rect.y, rect.width, rect.height, GL_BGRA_EXT, GL_UNSIGNED_BYTE, buffer
	);
    }
    glPixelStorei (GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei (GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei (GL_UNPACK_SKIP_ROWS, 0);
    glBindTexture (GL_TEXTURE_2D, 0);
}

int RenderHandler::getWidth () const { return this->m_webdata->getWidth (); }

int RenderHandler::getHeight () const { return this->m_webdata->getHeight (); }

// Must be the color texture attached to the wallpaper FBO — not the FBO name
// itself. Binding the FBO id as GL_TEXTURE_2D leaves the wallpaper black.
GLuint RenderHandler::texture () const { return this->m_webdata->getWallpaperTexture (); }