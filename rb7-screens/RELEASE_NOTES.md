# rb7-screens: first public build

Screens for the DDJ-RZX under rekordbox 7.3.0 and 7.2.20, plus a finder for
other versions, and an emulator (preview.bat, needs Python and Pillow) that
shows the screens without the controller. See README.txt inside the zip.

Data reading checked on both versions. Touch and screen buttons of the new
layout have not been tried on hardware.

Unsupported third-party software; use at your own risk.

Update: settings are now one file, `rzx.ini`, in the rekordbox folder beside
`version.dll`, with the log (off unless `log=1`) beside it. Nothing is read from
`C:\tmp` any more. Upgrading: run `install.bat` again, choose `I`.

Update 2: TIME MODE and AUTO CUE buttons update the screens at once; fixed a
fault when reconnecting a dropped screen connection; sliding sideways on the
Sampler Repeat page no longer moves the Beat FX level. Not yet tried on a
controller.
