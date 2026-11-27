/* RX AmiNotis:Rexx/PostExample.rexx */
if ~show('P', 'AMINOTIS') then exit 10
options results
address AMINOTIS
'APP MyBackup ID nightly TITLE "Backup complete" TEXT "12 files copied"'
say result
exit rc
