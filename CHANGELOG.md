# Changelog

## 4.4.3

- Setup now installs only the toolbar method Windows 10 or Windows 11 uses, so setup is faster and less is left on disk

## 4.4.2

- The old author's name, copyright notices and website links are gone from the program and the installer
- The Configuration window title now shows the NetSpeedMonitor version and whether the Windows 10 or Windows 11 taskbar is in use

## 4.4.1

- Fixed the toolbar menu on the new Windows 11 taskbar only opening occasionally when right clicked

## 4.4.0

- NetSpeedMonitor now sits on the new Windows 11 taskbar next to the notification area
- The toolbar on the new Windows 11 taskbar is transparent and keeps your font, color and layout settings
- The toolbar on the new Windows 11 taskbar moves with the taskbar, hides with it and comes back when Explorer restarts
- The toolbar on the new Windows 11 taskbar starts with Windows and stops when you close it or uninstall NetSpeedMonitor
- Setup and uninstall now close and reopen the toolbar on the new Windows 11 taskbar without leaving old files behind

## 4.3.1

- Fixed the toolbar Tooltip changing too often to read, it now updates every half second
- Fixed the toolbar Tooltip jumping around and updating each time the mouse moves over the toolbar
- Fixed program speeds in the toolbar Tooltip starting far too high or too low in the first second after you hover
- The toolbar Tooltip is now smaller, with smaller text and less empty space

## 4.3.0

- The toolbar Tooltip and Connections now show the name of the program where they used to show only a PID
- A program that has already closed keeps its name and icon in the toolbar Tooltip instead of turning into a PID
- Windows services are now listed by name, such as svchost.exe: DNS Client, in the toolbar Tooltip and Connections

## 4.2.0

- An update now installs over the running toolbar with one click, with no need to unpin or uninstall it or restart Explorer first
- The taskbar goes away for about two seconds at the end of an update and comes back with the new version of the toolbar
- Setup no longer asks to close applications or to restart the PC when the toolbar is on the taskbar
- Uninstalling NetSpeedMonitor now takes the toolbar off the taskbar by itself
- Fixed setup and uninstall getting stuck on "Shutting down applications" while the toolbar is on the taskbar
- Fixed the question about showing NetSpeedMonitor on the taskbar never coming up on a PC that has not had it before

## 4.1.3

- Fixed the list of programs in the toolbar Tooltip showing up seconds late, or not at all for a short download
- The list of programs in the toolbar Tooltip now updates four times a second
- A program that just stopped using the network stays in the toolbar Tooltip for five seconds and shows 0 Kbps
- The NetSpeedMonitor service now measures the whole time the toolbar is on the taskbar, so the list of programs is ready at once
- The list of programs in the toolbar Tooltip stays empty if a tweak has turned off the Windows driver tdx

## 4.1.2

- Fixed the question about showing NetSpeedMonitor on the taskbar opening behind other windows after setup

## 4.1.1

- Fixed the list of programs in the toolbar Tooltip staying empty
- Fixed Connections not showing how fast each process is using the network

## 4.1.0

- The toolbar Tooltip now lists every program using the network right now, with its icon and speed, like Task Manager
- Program speeds in the toolbar Tooltip are shown in Kbps or Mbps, whichever fits
- The toolbar Tooltip no longer shows System Uptime

## 4.0.0

- NetSpeedMonitor now needs Windows 7 or newer, so Windows XP, Windows Server 2003 and Windows Vista are no longer supported
- The old Windows XP and Vista files and their translations are removed (7 files deleted, 5 MB freed)
- The installer is half the size, 1.8 MB instead of 3.6 MB
- The message The main dll was not found! is now always in English

## 3.3.0

- The toolbar Tooltip now shows the programs using the network the most right now, with their speed
- Connections now shows how fast each process is using the network, such as chrome.exe (2 connections, 1.60 Mbit/s)
- The installer adds the NetSpeedMonitor service, which measures each program only while the Tooltip or Connections is open
- NetSpeedMonitor is now English only, the German, Italian, Russian and Spanish translations are removed (4 files deleted, 71 KB freed)
- The NetSpeedMonitor toolbar file nsm.dll is 59 KB smaller
- The Language box is gone from the General tab of the Configuration and from Welcome to NetSpeedMonitor
- Website, Online Documentation and Release Notes now always open the English pages

## 3.2.0

- The toolbar Tooltip has a new Windows 11 look, with the download and upload speeds shown large at the top
- The arrows in the toolbar Tooltip use your Windows accent color
- The toolbar Tooltip now shows MB or GB next to every Month, Today and Session amount
- The toolbar Tooltip now lists download and upload in the same order as the toolbar
- The toolbar Tooltip now turns light or dark together with the Windows taskbar
- Connections now groups its rows under each process, such as chrome.exe (2 connections)
- Each process in Connections can be collapsed by clicking its heading
- Fixed the Connections list scrolling away from the row under the mouse on every refresh

## 3.1.5

- Precision in the General tab is now called Detail
- The Double Click action Change Precision is now called Change Detail

## 3.1.4

- The Precision box in the General tab now shows how the speed will look, such as 12.34, instead of the number of decimals

## 3.1.3

- Fixed the font quality box in the Layout tab cutting off choices such as Nonantialiased
- Fixed choices such as Izquierda and Середина being cut off under Inner Position in the Layout tab
- Horizontal and Vertical under Inner Position in the Layout tab now sit on their own lines with wider boxes
- Fixed some Italian and Russian Double Click actions being cut off in the General tab
- The Bitrate and Precision boxes in the General tab are now a little wider so MiB/min fits
- Value Width in the Layout tab now starts at 4 instead of 6, so the toolbar is narrower with less empty space before the speeds

## 3.1.2

- The toolbar now shows D↓ in front of the download speed and U↑ in front of the upload speed instead of the arrows alone
- Fixed long Network Interface names and other entries being cut off when a list is opened in the NetSpeedMonitor windows

## 3.1.1

- The toolbar now shows the download speed on the top line and the upload speed on the bottom line
- Change Line Order in the Layout tab now puts the upload speed on the top line and the download speed on the bottom line
- The toolbar and its Tooltip now show speeds in Mbit/s instead of kbit/s

## 3.1.0

- The NetSpeedMonitor windows have a new Windows 11 look, with bold headings instead of the old boxes around each group of settings
- Buttons, check boxes and radio buttons in the NetSpeedMonitor windows are now rounded and use your Windows accent color
- The tabs of the Configuration window are now flat, with an accent color line under the selected tab
- The small refresh, folder, pause, play, info and arrow buttons now show Windows 10 and 11 icons instead of the old Windows XP icons
- Links such as Online Documentation and Import Wizard are no longer underlined and use your Windows accent color
- The progress bar of the Import Wizard and Export Wizard is now a thin Windows 11 style bar
- On Windows 11 the title bar of the NetSpeedMonitor windows now has the same color as the rest of the window
- Fixed the Configuration window cutting off the right and bottom edge of every tab
- Fixed Configuration, Data Traffic and Welcome to NetSpeedMonitor picking the wrong Network Interface when two names start the same
- Fixed Check for Updates being offered as a Double Click action although it did nothing

## 3.0.3

- Fixed the toolbar Tooltip no longer showing the current Sent and Recv speeds next to Month, Today and Session
- Fixed Data Traffic no longer grouping days under their month and months under their year
- Fixed Data Traffic and Connections no longer sorting when a column header is clicked
- Fixed Connections no longer showing the icon of each process
- Fixed Connections refreshing every two seconds instead of every second
- Fixed the toolbar menu no longer showing Info in bold and the icons next to Data Traffic and Connections
- Fixed Data Traffic staying clickable in the toolbar menu while Traffic Logging is turned off
- Fixed Monitoring On and Monitoring Off showing a dot instead of a check mark in the toolbar menu
- Fixed Configuration Reset closing the Configuration window instead of showing the default values in it
- Fixed Configuration Reset not bringing back the question asked before closing the toolbar
- Fixed Add description row in the Export Wizard writing different column names than earlier versions of NetSpeedMonitor

## 3.0.2

- Fixed the Double Click action Change Network Interface Status doing nothing instead of turning the network interface off and on
- Change Network Interface Status asks for administrator permission when Windows does not allow the change without it

## 3.0.1

- Fixed the NetSpeedMonitor windows opening in the top left corner of the screen instead of the middle
- Fixed the toolbar Tooltip looking too big and untidy
- The toolbar Tooltip title now shows only the network interface name

## 3.0.0

- NetSpeedMonitor has been rewritten from scratch for Windows 7 and newer, while Windows XP and Vista keep the old version
- The NetSpeedMonitor windows now use Segoe UI, the Windows 10 and 11 font, instead of the old Windows XP font
- The NetSpeedMonitor windows now turn dark when the Windows app mode is set to Dark
- Data Traffic and Connections now highlight the selected row the way File Explorer does
- The toolbar Tooltip has a new look that follows the Windows app mode and has rounded corners on Windows 11

## 2.6.0

- The toolbar now shows ↑ and ↓ in front of the upload and download speeds instead of U: and D:
- Fixed the toolbar text starting out white and unreadable on a light Windows 10 or 11 taskbar
- Fixed the misspelled "Glowsize", "Change Lineorder" and "Change Alignement" in the Layout tab of the English Configuration window
- Fixed misspelled words in the English messages shown after a Configuration Reset
- Fixed misspelled words in the English Additional Information message of the Database tab

## 2.5.9

- Fixed NetSpeedMonitor crashing when Close was clicked in the toolbar's right click menu
- Fixed a double click on the toolbar crashing NetSpeedMonitor when Double Click was set to an action such as Open Data Traffic Dialog

## 2.5.8

- NetSpeedMonitor no longer checks the internet for updates by itself
- Check for Updates is gone from the menu
- Automatically check for Updates and Check now are gone from the Configuration window
- The Feedback e-mail address is gone from the Info window

## 2.5.7

- The "Contribute to NetSpeedMonitor" donation window no longer pops up two minutes after NetSpeedMonitor starts
- The PayPal logo that opened a donation page is gone from the Info window
- Fixed Clear Database leaving Data Traffic empty with no Network Interface selected until Windows was restarted
- Fixed Data Traffic and Connections showing old data when opened again after being closed with the Close button
- Fixed cut off texts such as "What is a Tooltip?" showing only "What is a" and "Import Wizard" showing only "Import"
- Fixed the NetSpeedMonitor windows using up a little more of the Windows drawing resources every time they were redrawn
- The Info window now shows the installed version instead of 2.5.4.0

## 2.5.6

- The installer no longer shows the Paypal donation page between Welcome and the End-User License Agreement

## 2.5.5

- Fixed the installer stopping with "Operating System not supported" on Windows 8, 8.1, 10 and 11
