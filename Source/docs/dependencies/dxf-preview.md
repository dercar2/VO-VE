# DXF Preview

## Decision

Use a saved `THUMBNAILIMAGE` first. In its absence, render supported planar ASCII DXF
model-space outlines in the existing isolated document worker. A bounded reader collects
geometry during the same sequential scan; no reopen, external references, CAD runtime,
new dependency, UI-thread parsing or separate disk cache. Only rasterize after clean EOF.
Both paths use the existing source validation, QOI output and cache (`document.dxf`, v2).
The drawing is an sRGB preview for identification, not a plot or a manufacturing input.

## Geometry

- LINE, ARC, CIRCLE, ELLIPSE, thin 2D POLYLINE/LWPOLYLINE with bulges, cubic polynomial
  SPLINEs with repeated knots, and simple in-document BLOCK/INSERT transforms.
- Respect hidden/frozen layers and paper-space exclusion. Adapt colours to white; line
  weights and dash styles are not reproduced. Fit cubic control bounds with Y inverted.
- Unsupported visible objects (including text, hatches, external references and wide
  polylines) prevent a partial render. Do not promise arbitrary 3D, fonts or layouts.
- Bound geometry to 1,000,000 groups, 65,536 records, 131,072 points, 4,096 layers and
  4,096 blocks. Limit nesting to 12, expansion work to 131,072 units, output to 65,536
  curves, 2,048 px and a 16-million-sample raster budget. Failure discards the drawing
  but does not stop scanning for a later saved image within the existing input limits.

## Format contour

- ASCII code/value pairs only. Binary DXF is reported as unsupported.
- For saved images a real `SECTION` / `THUMBNAILIMAGE` structure is required; the `.dxf` suffix only selects the
  candidate handler.
- Group `90` supplies the exact image byte count. One or more group `310` records supply hexadecimal
  image chunks. Odd, non-hex, missing or mismatched data fails closed.
- The saved image is a headerless Windows DIB. VO-VE accepts only documented 12/40/52/56/108/124-byte
  headers, validates the palette/mask extent and size, adds only the BMP file header, then delegates
  pixel and color validation to the existing raster decoder. A V5 DIB carrying profile payload is
  currently rejected because its packed pixel/profile ordering needs a real writer corpus.
- The source is read in 64 KiB windows. A line is limited to 4 KiB, scan to 512 MiB, pair count to
  16,777,216 and embedded image to 16 MiB. Worker time, memory and output limits remain unchanged.
- The source identity is revalidated after extraction. The dedicated handler id/version prevents a
  stale result from another decoder contour from being reused.

## Verification

Generated fixtures cover a valid DIB, LF/CRLF input, the official group-310 line limit, absent
thumbnail, byte-count mismatch, invalid hex, nested/truncated sections, hard scan/pair limits,
unrelated text, binary DXF and conservative V5 rejection. The valid fixture is exercised through
extraction, raster decoding, QOI encoding, helper routing, isolated worker and persistent-cache
reopen/scale reuse on Windows and Linux.

Geometry tests cover curves, repeated knots, layer visibility, transform order, cyclic
blocks, missing vertices, widths, unsupported objects and thumbnail priority. The worker
test fetches 512/160/512 from reopened caches with a single render. Optional
`VOVE_TEST_DXF_NETWORK_DIR` creates and removes a unique synthetic file in an approved
test folder. `VOVE_TEST_DXF_PATH` and `VOVE_TEST_DXF_REFERENCE_PNG` are read-only local
comparison inputs; never publish customer assets.

Official references:

- [Autodesk THUMBNAILIMAGE section group codes](https://help.autodesk.com/cloudhelp/2025/ENU/AutoCAD-DXF/files/GUID-F0369984-9699-40D5-8F9A-139491A14231.htm)
- [Autodesk: binary chunk interpretation and DIB thumbnail](https://blog.autodesk.io/dxf-files-binary-chunk-interpretation/)
- [Autodesk: DXF thumbnails are not generally provided in Explorer](https://www.autodesk.com/support/technical/article/caas/sfdcarticles/sfdcarticles/DXF-files-don-t-show-in-the-Windows-Explorer-Preview-Pane-or-as-thumbnails.html)
