<!-- Public domain. No rights reserved. Wholly AI-authored. -->

# Running the original PMCTLS.DLL

**IBM's `PMCTLS.DLL` runs as a guest module on top of 2ine's own PMMERGE.** The slider,
value set, notebook, container, spin button and circular slider are then IBM's code,
drawing through 2ine's window manager and GPI. This is experimental: the controls are
created, filled and painted, but several draw incorrectly (see [Status](#status)).

The loader prefers a guest `.DLL` found beside the program over 2ine's native module of
the same name, so no switch is needed: put the DLL next to the executable.

## What you need

2ine does not ship IBM files. From an OS/2 Warp 4.52 installation, copy beside the
program:

| File | Why |
|---|---|
| `PMCTLS.DLL` | the controls |
| `FFST.DLL` | `PMCTLS.DLL` imports `FFSTProbe`; 2ine has no FFST module |

`PMMLE.DLL` and `PMDRAG.DLL` are forwarders to `PMCTLS.DLL` and are not needed for the
controls above.

## Class registration

On OS/2, PM calls PMCTLS to register its window classes. 2ine does not do this for a
guest `PMCTLS.DLL` yet, so a program has to call the registration entry points itself.
They take no arguments and return `TRUE`:

| Ordinal | Entry | Class |
|---|---|---|
| 7 | `REGISTERBOOK` | `WC_NOTEBOOK` |
| 8 | `REGISTERVALUESET` | `WC_VALUESET` |
| 9 | `REGISTERSLIDER` | `WC_SLIDER` |
| 10 | `INITCONTAINER` | `WC_CONTAINER` |
| 11 | `REGISTERSPINBUTTON` | `WC_SPINBUTTON` |
| 23 | `REGISTERDIAL` | `WC_CIRCULARSLIDER` |

PMCTLS registers each class by its integer atom (`WC_SLIDER` is `0xFFFF0026`).
`WinRegisterClass` stores such a class as `#38`, and class lookup finds it there before
falling back to 2ine's built-in control of the same atom.

## The demo

[`tests/programs/ctldemo.c`](../tests/programs/ctldemo.c) is one window with every
control, filled with data, and a list box that logs each `WM_CONTROL` notification. It
registers a class only when `WinQueryClassInfo` does not find it, so the same executable
runs on OS/2. `ctldemo /R` registers all six regardless, which is what selects IBM's spin
button over 2ine's built-in one.

Build it with [Open Watcom 2](https://github.com/open-watcom/open-watcom-v2); its OS/2
headers are enough, the Toolkit is not required:

```sh
export WATCOM=/path/to/watcom PATH=$WATCOM/binl64:$PATH INCLUDE=$WATCOM/h:$WATCOM/h/os2
wcc386 -za99 -bt=os2 -mf -5 -Ox tests/programs/ctldemo.c
wlink system os2v2_pm name ctldemo.exe option stack=262144 file ctldemo.obj \
    import RegisterNotebook PMCTLS.7 import RegisterValueSet PMCTLS.8 \
    import RegisterSlider PMCTLS.9 import RegisterContainer PMCTLS.10 \
    import RegisterSpinButton PMCTLS.11 import RegisterCircularSlider PMCTLS.23
```

Run it from the directory that holds `ctldemo.exe`, `PMCTLS.DLL` and `FFST.DLL`:

```sh
TWOINE_BACKEND=native TWOINE_LIBPATH=build/runtime build/runtime/lx_loader ctldemo.exe /R
```

## What 2ine provides for it

`PMCTLS.DLL` has 316 imports. These were missing and are now implemented:

| Module | Ordinal | Export | Notes |
|---|---|---|---|
| PMMERGE | 5047 | `GpiLoadBitmap` | forwarder to PMGPI |
| PMMERGE | 5132, 5153 | `WinCreateCursor`, `WinDestroyCursor` | accepted; no cursor is drawn |
| PMMERGE | 5181 | `WinGetClipPS` | clips to the window; the sibling argument is ignored |
| PMMERGE | 5202 | `WinInSendMsg` | |
| PMMERGE | 5253 | `WinQueryAtomLength` | |
| PMMERGE | 5361 | `WinSetPointerOwner` | checks the handle only |
| PMMERGE | 5418, 5420 | `WinMspAlloc`, `WinMspInit` | shared-memory pool; `_Optlink` |
| PMMERGE | 5424–5429, 5475 | `WinXXAllocMem`, `WinXXCreateHeap`, `WinXXDestroyHeap`, `WinXXFreeMem`, `WinXXReallocMem`, `WinXXCreateHeap2` | PM private heaps |
| PMMERGE | 5472 | `CtlQueryColor` | see below |
| PMGPI | 531 | `GpiSetLineWidth` | accepted; cosmetic lines stay one pixel wide |
| PMGPI | 558 | `GpiPolyLineDisjoint` | |
| PMGPI | 620 | `GpiSetBitmapOwner` | checks the handle only |
| PMWIN | 761, 801 | `WinInSendMsg`, `WinQueryAtomLength` | forwarders to PMMERGE |

`WinMspInit` and `WinMspAlloc` use IBM's `_Optlink` convention: the first three
arguments arrive in EAX, EDX and ECX. `api32.json` describes them with the convention
`LX_ABI_OPTLINK32` (at most 12 argument bytes, no callee pop); both execution backends
deliver the three registers as consecutive argument words.

### CtlQueryColor

PMCTLS asks PMMERGE for the colour of each part it paints by an index into PMMERGE's
control colour map. Every value in 2ine's map
([`ctlcolor.c`](../os2/ps/pmmerge/controls/pmwctls/ctlcolor.c)) is a documented PM
constant: a `PP_*` presentation parameter, `QPF_*` options, and a `SYSCLR_*` index or
RGB default. The index is not documented: which of the 202 positions stands for which
part of which control is a private interface between the two DLLs, and that assignment
was read from the Warp 4.52 `PMMERGE.DLL`. PMMERGE also maps the result to the nearest
palette entry on a palette display; 2ine's displays are direct colour, so it does not.

## Status

Checked with `ctldemo /R` on the native i386 backend.

| Control | Works | Known defects |
|---|---|---|
| Slider | creation, ticks, arm position, painting | scale text is clipped at the top |
| Value set | colour items, selection, painting | |
| Spin button | limits, value, text array | arrow glyphs are distorted |
| Circular slider | range, value, scale, title | the pointer is drawn at the wrong angle |
| Container | details view, records, selection, scroll bars | title is truncated; columns after the first are empty |
| Notebook | pages, page windows, status text, page buttons | only the last major tab is drawn; parts of the tab area are left unpainted |

Mouse and keyboard handling of the controls has not been reviewed.

A missing import ends the process when it is called. These are still missing and were
not reached by the demo:

| Module | Imports |
|---|---|
| PMMERGE | `WinCallMsgFilter` (5120), `WinLockWindowUpdate` (5228), `WinQueryPaletteMode` (5276), `WinStretchPointer` (5388), `WinSubstituteStrings` (5390), `WinAugmentPointer` (5416), `WinQueryDaxData` (5447), data `FPen` (6201), data `VPAULDefaultColors` (6206) |
| PMGPI | `GpiExcludeClipRectangle` (391), `GpiSetMarker` (533), `GpiQueryFontAction` (576), `GpiQueryCharStringPos` (584), `GpiQueryCharStringPosAt` (585), `GpiSetDCOwner` (619), `DevPostEscape` (729) |
| PMGRE | `GreNLS` (501) |
| DOSCALLS | `THK32ALLOCMEM` (115), `THK32FREEMEM` (116), `THK16_UNITHUNK` (576), `HT16_STARTUP` (577), `HT16_CLEANUP` (578) |

## Not done

- PMMERGE does not call the registration entry points of a guest `PMCTLS.DLL` itself.
- 2ine has no FFST module, so the original `FFST.DLL` is required.
- The portable (Unicorn) backend runs the `_Optlink` bridge test but has not run the demo.

[GUI](gui.md) · [Guest ABI](guest-abi.md) · [Native execution](native-execution.md)
