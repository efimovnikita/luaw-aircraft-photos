# LUAW Aircraft Photos

A client-side mod for the *Line Up and Wait* ATC simulator that displays real-world aircraft photographs and concise performance reference data for the currently selected flight.

## Language

**Flight**:
An active aircraft or ground vehicle tracked by the simulator (airliner, general aviation, military, helicopter, or tug), identified by its callsign, Aircraft Type, and optional Operator.
_Avoid_: Plane, unit, target, bogey

**Aircraft Type**:
One of the 68 canonical ICAO type designators defined in the simulator's `aircraft_types.json` (e.g., `A320`, `B738`, `C172`, `EC35`, `TUG`) together with its performance profile (name, engine class, wake category, dimensions, speeds, and runway limits).
_Avoid_: Model, airframe, class

**Operator**:
The airline or operating organization assigned to a Flight, used as an optional livery refinement when resolving a Photo Asset.
_Avoid_: Carrier, airline, livery

**Flight Card**:
The simulator's native right-hand detail panel (`FlightPanel`) shown for the currently selected Flight, where the mod embeds its Photo Trigger button.
_Avoid_: Strip, detail box, inspector

**Photo Trigger**:
The compact icon button placed inside the Flight Card header that toggles the Photo Window on and off.
_Avoid_: Camera icon, open button

**Photo Window**:
The non-modal, draggable, medium-sized (~420×320 px) overlay that displays the Photo Asset and Tech Summary for the active Flight without pausing the simulation. It updates live on Flight switches, retains the last shown Flight when selection is cleared, and closes manually or upon leaving a shift.
_Avoid_: Popup, modal, preview, lightbox

**Photo Asset**:
A local image file stored in the Photo Library and resolved for a Flight in priority order: operator-specific (`<ICAO>_<OPERATOR>.<ext>`) first, falling back to type-generic (`<ICAO>.<ext>`).
_Avoid_: Picture, thumbnail, sprite

**Photo Library**:
The local `aircraft_photos/` directory alongside the game executable holding the baseline 68 type photos and any user-supplied operator overrides.
_Avoid_: Cache, asset pack, gallery

**Photo Placeholder**:
The fallback visual state displayed inside the Photo Window when no matching Photo Asset exists on disk, preserving access to the Tech Summary and showing the missing ICAO code.
_Avoid_: Empty state, broken image

**Tech Summary**:
The compact 1–2 line educational reference block beneath the photograph inside the Photo Window, sourced directly from the Flight's Aircraft Type data (full name, engine class, wake category, dimensions, and key speeds/runway figures).
_Avoid_: Specs, telemetry, tooltip

**Companion App**:
The standalone zero-resident Windows executable (`luaw-aircraft-photos.exe`) distributed alongside the prebuilt proxy DLL and baseline Photo Library that handles installation, restoration, Photo Library management, configuration, and diagnostics outside the game process.
_Avoid_: Installer, GUI tool, configurator app

**Original DLL Backup**:
The local `.orig.dll` copy of the game's unmodified `libluawgeometry.windows.template_release.x86_64.dll` kept in the game directory and loaded at runtime by the proxy DLL to forward native geometry calls.
_Avoid_: Vanilla backup, `.bak` copy, stock DLL

**Operator Override**:
A user-supplied image file (`<ICAO>_<OPERATOR>.<ext>`) in the Photo Library that takes precedence over the baseline type-generic photograph for flights matching both Aircraft Type and Operator.
_Avoid_: Custom skin, livery file, texture override
