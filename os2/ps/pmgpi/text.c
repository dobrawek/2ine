/* Public domain. No rights reserved. Wholly AI-authored. */
/* Character strings and their attributes: GpiCharString*, angle, shear,
   direction and alignment. Positioned strings use explicit character
   advances when CHS_VECTOR is set. */
#include "os2/include/private/export.h"
#include "os2/include/pmgpi.h"
#include "os2/include/private/pmwinp.h"
#include "os2/include/private/pmgrep.h"
#include "os2/ps/common/pm_text.h"
#include "host/font.h"
#include "os2/ps/pmgpi/internal.h"

/* Bounds the host work for one string. */
enum
{
    MAX_STRING_CHARS = 65536
};

/* Moves a string's start so that the given point is where the text alignment puts it:
   the left end, centre or right end of the string, and its baseline, top, half-height or
   bottom. `advances` replaces the font's own advances when not NULL. */
static BOOL aligned_start(PresentationSpace *ps, LxHostFont *font, const LxHostFontMetrics *metrics,
                          LONG count, PCH text, PLONG advances, POINTL *point)
{
    if (ps->text_horizontal == TA_CENTER || ps->text_horizontal == TA_RIGHT)
    {
        int64_t width = 0;
        for (LONG i = 0; i < count; i++)
        {
            LONG step = advances ? advances[i]
                                 : lx_host_font_advance(font, lx_pm_codepoint((uint8)text[i]));
            width += (step > 0 ? step : 0) + lx_pm_char_extra(ps);
        }
        int64_t x = point->x - (ps->text_horizontal == TA_CENTER ? width / 2 : width);
        if (x < INT32_MIN || x > INT32_MAX)
            return FALSE;
        point->x = (LONG)x;
    }
    int64_t y = point->y;
    if (ps->text_vertical == TA_TOP)
        y -= metrics->ascent;
    else if (ps->text_vertical == TA_HALF)
        y -= (metrics->ascent - metrics->descent) / 2;
    else if (ps->text_vertical == TA_BOTTOM)
        y += metrics->descent;
    if (y < INT32_MIN || y > INT32_MAX)
        return FALSE;
    point->y = (LONG)y;
    return TRUE;
}

BOOL GpiQueryCharStringPosAt(HPS handle, PPOINTL start, ULONG flags, LONG count, PCH text,
                             PLONG advances, PPOINTL output)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || !start || !output || count < 0 || count > MAX_STRING_CHARS || (count && !text) ||
        (flags & ~CHS_VECTOR) || ((flags & CHS_VECTOR) && count && !advances))
        return FALSE;
    LxHostFont *font = lx_pm_font(handle);
    LxHostFontMetrics metrics;
    POINTL point = *start;
    if (!lx_host_font_metrics(font, &metrics) ||
        !aligned_start(ps, font, &metrics, count, text, flags ? advances : NULL, &point))
        return FALSE;
    output[0] = point;
    for (LONG i = 0; i < count; i++)
    {
        LONG step = flags ? advances[i] : lx_host_font_advance(font, lx_pm_codepoint((uint8)text[i]));
        int64_t next = (int64_t)point.x + step + lx_pm_char_extra(ps);
        if (next < INT32_MIN || next > INT32_MAX)
            return FALSE;
        point.x = (LONG)next;
        output[i + 1] = point;
    }
    return TRUE;
}

BOOL GpiQueryCharStringPos(HPS handle, ULONG flags, LONG count, PCH text, PLONG advances,
                           PPOINTL output)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    return ps && GpiQueryCharStringPosAt(handle, &ps->position, flags, count, text, advances, output);
}

LONG GpiCharStringPosAt(HPS handle, PPOINTL start, PRECTL rect, ULONG flags, LONG count, PCH text,
                        PLONG advances)
{
    TRACE_NATIVE("GpiCharStringPosAt(%u, %d,%d, %d,%d-%d,%d, %#x, %d, '%.*s', %p)", (uint)handle,
                 start ? (int)start->x : 0, start ? (int)start->y : 0, rect ? (int)rect->xLeft : 0,
                 rect ? (int)rect->yBottom : 0, rect ? (int)rect->xRight : 0,
                 rect ? (int)rect->yTop : 0, (uint)flags, (int)count,
                 text && count > 0 ? (int)count : 0, text ? (const char *)text : "", advances);
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || !start || count < 0 || count > MAX_STRING_CHARS || (count && !text) ||
        (flags &
         ~(CHS_OPAQUE | CHS_VECTOR | CHS_LEAVEPOS | CHS_CLIP | CHS_UNDERSCORE | CHS_STRIKEOUT)) ||
        ((flags & (CHS_OPAQUE | CHS_CLIP)) && !rect) ||
        ((flags & CHS_VECTOR) && count && !advances))
        return GPI_ERROR;
    LxHostFont *font = lx_pm_font(handle);
    LxHostFontMetrics metrics;
    if (!lx_host_font_metrics(font, &metrics))
        return GPI_ERROR;
    const unsigned chars = GPI_PRIM_INDEX(PRIM_CHAR);
    POINTL saved = ps->position, point = *start;
    if (!aligned_start(ps, font, &metrics, count, text, (flags & CHS_VECTOR) ? advances : NULL,
                       &point))
        return GPI_ERROR;
    const POINTL first = point;
    if ((flags & CHS_OPAQUE) && !WinFillRect(handle, rect, ps->primitive_back[chars]))
        return GPI_ERROR;
    for (LONG i = 0; i < count; i++)
    {
        if (!lx_pm_text(handle, &point, 1, text + i, ps->primitive_color[chars],
                        (flags & CHS_CLIP) ? rect : NULL))
        {
            ps->position = saved;
            return GPI_ERROR;
        }
        LONG step = (flags & CHS_VECTOR)
                        ? advances[i]
                        : lx_host_font_advance(font, lx_pm_codepoint((uint8)text[i]));
        /* Character extra adds to font spacing and to an explicit increment vector. It is a
           FIXED value, rounded half away from zero. */
        if (ps->gpi.initialized)
            step += (LONG)((ps->gpi.char_extra + (ps->gpi.char_extra < 0 ? -(GPI_FIXED_ONE / 2LL)
                                                                         : GPI_FIXED_ONE / 2LL)) /
                           GPI_FIXED_ONE);
        if (step < 0)
            step = 0;
        int64_t next = (int64_t)point.x + step;
        if (next > INT32_MAX)
        {
            ps->position = saved;
            return GPI_ERROR;
        }
        point.x = (LONG)next;
    }
    if (flags & (CHS_UNDERSCORE | CHS_STRIKEOUT))
    {
        if (flags & CHS_UNDERSCORE)
        {
            LONG y = first.y + metrics.underline_position;
            RECTL line = {first.x, y, point.x,
                          y + (metrics.underline_size > 0 ? metrics.underline_size : 1)};
            if (!WinFillRect(handle, &line, ps->primitive_color[chars]))
                return GPI_ERROR;
        }
        if (flags & CHS_STRIKEOUT)
        {
            LONG y = first.y + metrics.strikeout_position;
            RECTL line = {first.x, y, point.x,
                          y + (metrics.strikeout_size > 0 ? metrics.strikeout_size : 1)};
            if (!WinFillRect(handle, &line, ps->primitive_color[chars]))
                return GPI_ERROR;
        }
    }
    ps->position = (flags & CHS_LEAVEPOS) ? saved : point;
    return GPI_OK;
}

LONG GpiCharStringPos(HPS handle, PRECTL rect, ULONG flags, LONG count, PCH text, PLONG advances)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    POINTL start = ps ? ps->position : (POINTL){0, 0};
    return ps ? GpiCharStringPosAt(handle, &start, rect, flags, count, text, advances) : GPI_ERROR;
}

LONG GpiCharStringAt(HPS handle, PPOINTL point, LONG count, PCH text)
{
    TRACE_NATIVE("GpiCharStringAt(%u, %d,%d, %d, '%.*s')", (uint)handle, point ? (int)point->x : 0,
                 point ? (int)point->y : 0, (int)count, text && count > 0 ? (int)count : 0,
                 text ? (const char *)text : "");
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || !point || count < 0 || (count && !text))
        return GPI_ERROR;
    POINTL first = *point;
    if (ps->text_horizontal > TA_LEFT || ps->text_vertical > TA_NORMAL_VERT)
    {
        LxHostFont *font = lx_pm_font(handle);
        LxHostFontMetrics metrics;
        if (!lx_host_font_metrics(font, &metrics) ||
            !aligned_start(ps, font, &metrics, count, text, NULL, &first))
            return GPI_ERROR;
    }
    return lx_pm_text(handle, &first, count, text, ps->primitive_color[GPI_PRIM_INDEX(PRIM_CHAR)],
                      NULL);
}

LONG GpiCharString(HPS handle, LONG count, PCH text)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    POINTL point = ps ? ps->position : (POINTL){0, 0};
    return ps ? GpiCharStringAt(handle, &point, count, text) : GPI_ERROR;
}

BOOL GpiQueryCharAngle(HPS handle, PPOINTL angle)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!angle || !ps)
        return FALSE;
    /* The current text renderer advances horizontally in device space. */
    *angle = ps->char_angle;
    return TRUE;
}

BOOL GpiQueryCharShear(HPS handle, PPOINTL shear)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!shear || !ps)
        return FALSE;
    /* Glyph outlines have no additional geometric shear applied. */
    *shear = ps->char_shear;
    return TRUE;
}

BOOL GpiQueryTextAlignment(HPS handle, PLONG horizontal, PLONG vertical)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!horizontal || !vertical || !ps)
        return FALSE;
    *horizontal = ps->text_horizontal;
    *vertical = ps->text_vertical;
    return TRUE;
}

BOOL GpiSetCharAngle(HPS handle, PPOINTL angle)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || !angle || angle->x < 0 || angle->y)
        return FALSE;
    ps->char_angle = *angle;
    return TRUE;
}

BOOL GpiSetCharShear(HPS handle, PPOINTL shear)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || !shear || shear->x || shear->y < 0)
        return FALSE;
    ps->char_shear = *shear;
    return TRUE;
}

BOOL GpiSetCharDirection(HPS handle, LONG direction)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || direction < CHDIRN_DEFAULT || direction > CHDIRN_LEFTRIGHT)
        return FALSE;
    ps->char_direction = direction;
    return TRUE;
}

LONG GpiQueryCharDirection(HPS handle)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    return ps ? ps->char_direction : CHDIRN_ERROR;
}

BOOL GpiSetTextAlignment(HPS handle, LONG horizontal, LONG vertical)
{
    PresentationSpace *ps = lx_pm_font_space(handle);
    if (!ps || horizontal < 0 || (horizontal > TA_RIGHT && horizontal != TA_STANDARD_HORIZ) ||
        (vertical != 0 && vertical != TA_NORMAL_VERT && vertical != TA_TOP && vertical != TA_HALF &&
         vertical != TA_BASE && vertical != TA_BOTTOM && vertical != TA_STANDARD_VERT))
        return FALSE;
    ps->text_horizontal = horizontal;
    ps->text_vertical = vertical;
    return TRUE;
}
