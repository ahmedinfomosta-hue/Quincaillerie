@echo off
rem MinGW-w64 (gcc). Pour 32 bits utilisez le gcc i686.
windres -O coff app.rc -o app.o
gcc -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -c sqlite\sqlite3.c -o sqlite3.o
gcc -O2 -Isqlite -municode -mwindows -static -s quincaillerie.c res_data.c sqlite3.o app.o -o Quincaillerie.exe -lcomctl32 -lgdiplus -lmsimg32 -lgdi32 -luser32
