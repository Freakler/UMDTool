# UMDTool
_One Tool to **Dump** them all. One Tool to **Support** them all and **Preserve** them for everyone._
<br />

Unlike all previous dumping tools this one approaches the UMD on a lower level. The biggest of shout-outs to Zecoxao for pushing things and Mr John Doe himself for his time and work making it finally possible to dump everything more or less in one go.

<table><tr>
<td><img src="https://github.com/Freakler/UMDTool/blob/master/pic/umdtool_000.png"></td>
<td><img src="https://github.com/Freakler/UMDTool/blob/master/pic/umdtool_002.png" width="235"><br>
<img src="https://github.com/Freakler/UMDTool/blob/master/pic/umdtool_003.png" width="235"></td>
</tr></table><br />

With UMDTool it is now possible to dump WHATEVER disc from one App including movies AND their previously undumpable SYSTEM volume! Other tools as well as USB-dumping is still totally fine to use _(when supporting the disc of course)_ and should create the same hashes / backups!
> [!NOTE]
> - Games will be dumped to **ms0:/ISO** and Media discs to **ms0:/ISO/VIDEO** automatically
> - Dumping region locked UMDs (even with ARK's fake-region feature) is currently not possible
<br />


### Some UMD trivia
A UMD can contain two independent ISO9660 volumes, **SYSTEM** and **USER**. The PSP mounts one volume at a time.<br>
A common example is a movie UMD with a firmware update. The update files are in the SYSTEM volume and the movie data is in the USER volume.

**Full Disc (Preservation Mode)** saves both volumes of a multi-volume UMD as one ISO for archival use. To use an individual volume, dump it separately. You can save the PFI and MKI from the Dump Options menu, and a logfile on the success screen.

<img src="https://github.com/Freakler/UMDTool/blob/master/pic/view.png">

> Why are there empty null-byte files inside the dumps on these multi-volume discs?

This has to do with how things are displayed in the VSH. The PSP needs ICON0.PNG, PIC1.PNG etc but most importantly the PARAM.SFO file which holds all info needed. 
With the USER volume mounted, you can press HOME, navigate the XMB and return to your movie.
The XMB still needs assets for the update on the SYSTEM volume. The USER volume can contain copies of the PNGs and PARAM.SFO, along with empty entries.
When you start the game or update from the XMB, the PSP switches to the SYSTEM volume.
<br><br>

### Media/Device Key Index
Each UMD has a small special area where keys necessary for decryption of the discs contents are located.. this is the **"Media Key Index"**. When a UMD is inserted into the PSP System this is one of the first things that is checked in the read process of the disc.

<img src="https://github.com/Freakler/UMDTool/blob/master/pic/mki.png">

On the PSP a similar Index exists inside the IDStorage, this is the **"Device Key Index"** which is unique for different region systems. 
Both Indexes will be compared against each other and in case the same Identifier is found in both, the system uses both keys for the decryption process of the discs actual data.
When there is no match the data simply can't be decrypted properly and the system returns an unknown region / disc could not be read error. 

And this is how region locking works on the PlayStation Portable! 

|Code | Identifier |Region           | PSP Model|
|-----|-----|------------------------|----------|
| 0xF | W   | "World"                | all      |
| 0x0 | J1  | Japan                  | PSP-X000 |
| 0x1 | UC2 | North America          | PSP-X001 |
| 0x2 | CEL | Europe                 | PSP-X004 |
| 0x3 | KR2 | Korea                  | PSP-X005 |
| 0x4 | CEK | United Kingdom         | PSP-X003 |
| 0x5 | MX2 | Latin America / Mexico | PSP-X010 |
| 0x6 | AU3 | Australia & NewZealand | PSP-X002 |
| 0x7 | E12 | Hong Kong              | PSP-X006 |
| 0x8 | TW1 | Taiwan                 | PSP-X007 |
| 0x9 | RU3 | Russia                 | PSP-X008 |
| 0xA | CN9 | China                  | PSP-X009 |

<br /><br />

## Installation
Copy the ```UMDTool``` folder into your ```/PSP/GAME/``` directory. 
<br />
<br /> 

## To-Do List
- allow any region disc being dumped
- eliminate the need to manually open/close the drive for swapping 
- Japanese target filename support
<br><br>

## Thanks & Greetings
- **Zer0Tolerance** for research <br>
- **zecoxao** for pushing things <br>
- **meetpatty** for OFW support <br>
- **Krazynez** for samples <br>
- **Acid_Snake** for libpspexploit <br>
- **raing3** for PSPTool <br>
- **Dark_AleX** for vlf lib <br>
- **Yoti** for code <br>
- **The_FloW** for code <br>
- **UMDatabase** for samples <br>
- **crozone** for testing <br>
- **martepato** for testing <br>
- **koutsie** for testing <br>
- **WindedHero** for testing <br>