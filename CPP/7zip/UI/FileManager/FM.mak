CFLAGS = $(CFLAGS) \
  -DZ7_LANG \
  -DZ7_DEVICE_FILE \
  -DZ7_WIN32_WINNT_MIN=0x0600 \
  -DZ7_EXPANDER_HEADLESS \

LIBS = $(LIBS) comctl32.lib htmlhelp.lib comdlg32.lib Mpr.lib Gdi32.lib dwmapi.lib gdiplus.lib shlwapi.lib version.lib powrprof.lib ../../../../ThirdParty/WebView2/$O/WebView2LoaderStatic.lib delayimp.lib
LFLAGS = $(LFLAGS) /DELAYLOAD:mpr.dll

FM_OBJS = \
  $O\ClassDefs.obj \
  $O\FM.obj \
  $O\FormatUtils.obj \
  $O\LangUtils.obj \
  $O\OverwriteDialog.obj \
  $O\PasswordDialog.obj \
  $O\ProgramLocation.obj \
  $O\PropertyName.obj \
  $O\RegistryUtils.obj \
  $O\StringUtils.obj \

MODERN_OBJS = \
  $O\ModernHost.obj \
  $O\ModernService.obj \

WIN_OBJS = $(WIN_OBJS) \
  $O\FileSystem.obj \
  $O\Net.obj \
  $O\SecurityUtils.obj \

C_OBJS = $(C_OBJS) \
  $O\DllSecur.obj \

# we need empty line after last line above
