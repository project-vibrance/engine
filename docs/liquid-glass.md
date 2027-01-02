# Liquid Glass

The engine provides shared glass materials and control responses. Applications
own their content, material choices and opening/closing behaviour.

## Material contract

`UiGlassOptions` selects the material and its backend. Liquid surfaces expose
independent refraction, blur, rim, dispersion and RGBA tint controls. Backdrop
sampling is bounded by the surface geometry and the reserved source halo.

At zero blur, glass samples the sharp backdrop at its refracted coordinates;
refraction does not enable a Gaussian filter. The compressed outer rim averages
the backdrop across each pixel's refracted footprint to prevent aliasing.
Positive blur adds the material's local contrast reduction and frosts larger
panels more strongly than controls. Higher settings rise to a fully frosted face.
Opaque caps bypass optical sampling. Foreground labels and icons retain their
normal paint order above the material.

On Windows a surface that paints its own fill keeps the glass behind it out of
sight wherever that fill is solid. The glass and its rim start where a vertical
gradient begins to clear, so no rim shows through the soft edge of a solid
island, card or cap. Surfaces with any other translucent fill keep the whole rim.

Windows with a backdrop region present through a composition drawing surface, so the
paint and the glass geometry reach the desktop in the same commit. A swap chain is
presented separately and can show the new paint over the previous glass for a frame.
The bridge returns to the swap chain if the drawing surface fails.

Glass inside a window samples the content beneath it. A change to that content also
repaints every glass surface that samples it, not only the changed element.

`LiquidGlassComponent::preserveBackdropColour` preserves source RGB independently
of refraction, blur and rim. The native Windows equivalent is
`SystemBackdropRegion::liquidPreserveBackdropColour`. Colour-preserving and
painted surfaces retain their separate material policies.

The optics are measured from `NSGlassEffectView` on macOS 27.0 at 2x, in a focused
window with the system Liquid Glass slider at its clearest setting. At 70%
refraction and 60% rim, zero blur matches the clear style and 15% blur matches the
regular style. Values between them interpolate. Lengths are in points and follow
the display scale.

The lens follows a circular arc, `depth * (1 - sqrt(1 - band * band))`, where
`band` rises from zero at the inner end of the bevel to one at the edge. Its size
depends only on the shorter side of the shape.

| Style | Bevel width | Depth at the edge |
| --- | --- | --- |
| Clear | 36% of the shorter side, up to 20 | 65% of the shorter side, up to 60 |
| Regular | 25% of the shorter side, up to 20 | 50% of the shorter side, up to 60 |

Flat edges bend content straight inwards. Around a corner the bend turns through
a square of 1.53 times the corner radius, limited to half the shorter side.
Neither style separates colours, so matching macOS exactly needs zero dispersion.

The rim lights the top and bottom edges and fades within 7.5 points. The sides
carry a thin dark line. Regular glass also picks up colour from immediately outside
its edge. The clear face lifts black slightly and keeps the backdrop's contrast.
The regular face follows the dark appearance and compresses highlights.

Regular glass changes with size. Controls up to 64 points keep a sharp image over a
soft one. Between 60 and 108 points the face darkens bright content, and by 165
points the backdrop is almost fully frosted. Clear glass stays sharp at every size.
Colour-preserving surfaces bypass the face tone. The material does not draw the
soft shadow that macOS places around large regular panels.

The portable renderer and Windows optical shader share the refraction profile.
Generated Metal shaders are checked against the shared HLSL source. Source, replay and
scratch bounds include the complete optical sampling footprint; viewport and
shape exclusions constrain output without changing the optical contour.

Joined surfaces size the lens, rim and surround from the nearest member shape,
blending where two shapes meet. The bounds of the joined region do not affect
the optics. `LiquidUnion2DComponent::set_second` accepts a taper that narrows
the second shape towards the first while the two separate.

## Control response

Control timing and proportions follow measurements from macOS. Slider and
switch thumbs begin lifting on pointer press and follow a timed curve in each
direction: 0.20 seconds for a switch, 0.15 seconds to lift and 0.18 seconds to
settle for a slider. A held switch thumb grows by 0.91 of its height across and
0.55 of its height down. A held slider thumb grows to 1.3 times its size. The
authored fill and outline fade as the thumb becomes clear glass over the track.
Colour separation follows the edge of the lens, and the shadow drops lower.
Release and cancellation reverse from the current shape. A dragged switch
changes state as its thumb crosses the middle of the track.

Glass buttons brighten evenly and grow by three points along their longer side
while pressed. Both effects ease out on release without a bounce.

A dropdown opens at once with its selected row over the control, stays inside
the visible bounds, highlights the row under the pointer with the accent colour
and fades out in 0.19 seconds. Set `UiDropdownOptions::pullDown` for a menu of
actions, which opens beneath its button without a tick.

The thumb uses the engine shader on DirectX 12, Vulkan and Metal so that its
displacement and source follow the current track. Authored glass surfaces can
select native material. Input values, commit callbacks and authored
gestures keep their existing ownership. A stationary held thumb and a settled
thumb stop invalidating retained frames once their visual state has settled.

Interactive glass stretches along a pull and compresses across it. A scene or
subtree marked with `UiLegacyLiquidElasticity` keeps its authored response.
A surface with `liquidMotion` disabled can set `crossCompression` and
`crossDistance` to narrow around its centre as its free edge is pulled away,
and `verticalLimits` to give its height separate stretch and compression limits.
`compressionResistance` sets how readily it squashes when pushed towards its
anchored edge, and `compressionLift` moves that edge along with the push.

## Linux desktop backdrop

Frosted Glass uses the compositor's standard blur request. Liquid Glass uses
the Vibrance Liquid Glass effect on KWin 6.8 for real desktop refraction on
Wayland and XWayland. The effect takes the refraction, blur and colour
separation values from Vibrance and uses the shared Vibrance refraction
profile. KWin samples the desktop and updates the lens with the island's
animated frame. Vulkan draws the cap gradient, tint and controls. A blur
setting of zero preserves sharp detail through the lens.
Without the effect, a compositor that offers standard blur can provide a
blurred backdrop for translucent surfaces.

On Linux, `./unixBuild.sh Release` stages the effect in the native engine
SDK when the installed KWin Wayland 6.8 and its development package match.
With `Release all`, the module is staged only for the host architecture. Use
`--no-kwin-glass` to skip the effect or `--kwin-glass` to require a staged
module on a build machine with the KWin 6.8 development packages. Building
the effect also uses Extra CMake Modules, the Qt 6 and KDE Frameworks
development files, KDecoration3, XCB, and the Wayland headers and scanner.

To install and enable the effect for your Plasma session, run this as your
desktop user from the engine directory.

```sh
./unixBuild.sh Release --install-kwin-glass
```

The script downloads and verifies the pinned [KWin Glass release](https://github.com/4v3ngR/kwin-effects-glass/releases/tag/20261016-6.8.0-support),
applies the Vibrance patch and stages the module in the engine SDK. The
install option discovers Qt's system plug-in directory, uses `sudo` to copy
a changed module and keeps a numbered backup when replacing it. It enables
the effect in `kwinrc` and asks the running KWin to load it. If the effect
was already loaded when its module was replaced, sign out and back in to
load the update.

The KWin Wayland module covers both Wayland and X11 app windows in a Plasma
Wayland session. A native Plasma X11 session uses a separate compositor ABI.
The effect runs alongside stock Blur using requests for Vibrance surfaces only.

For an offline build, point `VIBRANCE_KWIN_GLASS_ARCHIVE` at the cached
release archive. If the KDE development packages are in a separate prefix,
set `VIBRANCE_KWIN_GLASS_CMAKE_PREFIX_PATH` to that prefix.

The [Linux GLFW build](building.md#linux) supplies per-pixel transparency
on XWayland.

## Runtime and validation

The client chooses lens values for the running service. A service that reports
`liquidDwmArcLens` receives the circular-arc lens and sizes joined shapes
individually. Older services use an earlier profile that is close to linear and
bends the sides over a wider band than the top and bottom. They receive the closest
available approximation. The measured lens needs the updated service.

Windows reports optional native controls through its runtime capability word.
Unsupported controls are withheld from pinned older runtimes while a verified
replacement is staged. Signing out and back in activates the replacement.

### Windows service

The SDK stages the shared Windows runtime in
`share/vibrance_engine/windows-liquid-glass`. This component includes the
native service, session helpers and DWM runtime. It is versioned by the complete
bundle's SHA-256 fingerprint. Obtain the component from a trusted release
before approving installation. Its fingerprint verifies the deployment copy
and identifies the generation. Use the distribution's signature to establish
publisher identity.

From a terminal in that directory, verify and install the component. Windows
requests administrator approval when needed. An already elevated terminal
reports the exact failing operation if setup fails.

```powershell
.\VibranceGlassService.exe --verify
.\VibranceGlassService.exe --install
```

Running install again from a newer component updates the service. Running it
from the same component verifies and repairs the deployment and restarts the
service. The installed service starts automatically and waits in Session 0 for
eligible interactive sessions. LocalSystem provides the Windows privileges
required for the service to query the logged-on session token and launch the
fixed observer under that account. Only eligible administrator tokens belonging
to that session may initialise the existing backend. Standard-user sessions or
accounts denied the backend privilege use Composition glass.

The SCM sends session-change and resume notifications. Each eligible session
owns its observer and broker process group. The observer starts only after
unlock and defers backend startup during fullscreen or while locked. It waits
on the compositor process and uses a watchdog for readiness changes with no
waitable signal. The broker takes its runtime paths from the verified deployment
and its session. SCM retries a
failed service twice before stopping. The service also limits observer restarts
when failures persist within a logon session.

Clients read a versioned, read-only readiness marker for their own session.
Windows access controls restrict publication to the service. The existing DWM
ready event and protocol still determine when the renderer can use native
glass. The app uses Composition while native glass is absent, incompatible or
starting. An older runtime pinned in the compositor can require signing out
and signing back in to load a verified replacement.

Windows 11 22H2 and 23H2 share system files. Build 22631 can therefore ship a
`dwmcore.dll` with a 22621 file version. A matching PDB still needs to expose
the renderer interfaces used by the native backend. The 22621.4601 compositor
reported on build 22631 lacks several of these interfaces in its public PDB.
It uses Composition fallback and reports an unsupported renderer layout.
On build 22621 and later, the fallback uses the Windows host backdrop brush
and the Composition lens to approximate desktop refraction for shaped glass.
It serves both direct Composition backdrops and surfaces waiting for native
glass. The lens follows the Refraction setting, fades in smoothly from zero,
and preserves viewport fades and shape cut-outs.

Use `VibranceGlassService.exe --status` to inspect the service and your
session. The service writes lifecycle events to `%ProgramData%\VibranceLiquidGlass\service.log`.
The broker writes diagnostics to the user-and-session subdirectory. You can
disable automatic startup through Services as an administrator. Use
`VibranceGlassService.exe --uninstall` from an approved terminal to remove
the shared service and its verified executable bundles. Individual application
uninstallers leave it available for other clients. The per-session cache can
remain because Windows retains a backend that DWM has already loaded until
that compositor exits.

Installation disables verified legacy Vibrance Liquid Glass tasks before
starting the service. `VibranceGlassService.exe --migration-status` checks
for qualifying registrations without modifying them. The tasks are retained for
rollback. If you need to revert to
a prior scheduled-task release, remove the service first, then restore the
previous release and enable only its previously active, verified tasks.

For privileged validation, use a disposable Windows VM and record its OS build
and hardware.

1. Install explicitly and check the automatic service in Services. Restart the
   VM, confirm no observer starts before sign-in, then record the time from
   sign-in to readiness. Launch a client immediately and again after readiness.
   Check standard-user fallback and session isolation with a second user.
2. Exercise fullscreen, lock, unlock, disconnect, logoff and sleep. In the VM,
   simulate an observer or broker failure and a compositor restart. Confirm the
   bounded retry behaviour and that the client stays responsive.
3. Check verified-task migration, disabled-service fallback, signed-package
   provenance, update, rollback, repair and removal. Confirm a standard user
   cannot write the protected deployment or change the service configuration.
4. Use Windows Performance Recorder on equivalent old and new VM sessions.
   Compare service, observer and broker CPU time, context switches, private
   bytes, working set, GPU use, and app frame times. Record sign-in and
   recovery timings separately from rendering measurements.

Automated checks cover optical bounds, clear/blurred/tinted surfaces, colour
preservation, opaque caps, exclusions, shader parity and control interactions.
Vulkan 1.2 compatibility is checked separately. API support does not establish
performance or visual correctness on every device; see [Platforms](platforms.md).
