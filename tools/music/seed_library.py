#!/usr/bin/env python3
"""Insert gen_media.py output into a guest overlay's iOS 6 MediaLibrary.sqlitedb.
usage: seed_library.py <media dir> <overlay dir>   (guest must be stopped; DB schema must already exist = boot once)
Copies files to <overlay>/private/var/mobile/Media/iTunes_Control/Music/F00 and adds item/album/artist rows.
No artwork cache is written (see README notes): first test is whether Music shows songs at all."""
import os, sqlite3, shutil, sys, time, random
media, ov = sys.argv[1], sys.argv[2]
mob = ov + "/private/var/mobile/Media/iTunes_Control"
dbp = mob + "/iTunes/MediaLibrary.sqlitedb"
os.makedirs(mob + "/Music/F00", exist_ok=True)
for ext in ("-wal", "-shm"):  # drop stale WAL so our rows are the base
    if os.path.exists(dbp + ext): os.remove(dbp + ext)
db = sqlite3.connect(dbp)
rows = [l.rstrip("\n").split("\t") for l in open(media + "/manifest.tsv")]
now = int(time.time()) - 978307200
rnd = random.Random(1)
pid = lambda: rnd.getrandbits(62)
def rank(names): return {n: i + 1 for i, n in enumerate(sorted(set(names), key=str.lower))}
albums = rank(r[2] for r in rows); artists = rank(r[3] for r in rows); titles = rank("Track " + r[0] for r in rows)
def sm(name, order):
    db.execute("insert or ignore into sort_map(name,name_order,name_section,sort_key) values(?,?,?,?)", (name, order, 0, name.lower().encode()))
for d in (albums, artists, titles):
    for n, o in d.items(): sm(n, o)
apid = {n: pid() for n in artists}; alpid = {}
for tag, case, album, artist, fn, cover in rows:
    ipid = pid(); alpid.setdefault(album, pid())
    base = f"F00/{ipid & 0xffff:04X}{tag}.{fn.rsplit('.', 1)[1]}"
    shutil.copy(f"{media}/{fn}", f"{mob}/Music/{base}")
    sz = os.path.getsize(f"{mob}/Music/{base}")
    if not db.execute("select 1 from album where album_pid=?", (alpid[album],)).fetchone():
        db.execute("insert into album(album_pid,album,sort_album,album_artist_pid,representative_item_pid,grouping_key,cloud_status,artwork_cache_id,user_rating,all_compilations) values(?,?,?,?,?,?,0,0,0,0)",
                   (alpid[album], album, album, apid[artist], ipid, album.lower()))
    if not db.execute("select 1 from item_artist where item_artist_pid=?", (apid[artist],)).fetchone():
        db.execute("insert into item_artist(item_artist_pid,item_artist,sort_item_artist,series_name,grouping_key,cloud_status,representative_item_pid) values(?,?,?,'',?,0,?)", (apid[artist], artist, artist, artist.lower(), ipid))
        db.execute("insert into album_artist(album_artist_pid,album_artist,sort_album_artist,grouping_key,cloud_status,artwork_cache_id,representative_item_pid) values(?,?,?,?,0,0,?)", (apid[artist], artist, artist, artist.lower(), ipid))
    db.execute("insert or ignore into genre(genre_id,genre,grouping_key,cloud_status,representative_item_pid) values(1,'Test','test',0,?)", (ipid,))
    db.execute("""insert into item(item_pid,media_type,title_order,title_order_section,item_artist_pid,item_artist_order,item_artist_order_section,series_name_order,series_name_order_section,album_pid,album_order,album_order_section,album_artist_pid,album_artist_order,album_artist_order_section,composer_pid,composer_order,composer_order_section,genre_id,genre_order,genre_order_section,disc_number,track_number,location_kind_id,store_link_id,category_id,base_location_id,exclude_from_shuffle)
        values(?,?,?,0,?,?,0,0,0,?,?,0,?,?,0,0,0,0,1,1,0,1,1,1,0,0,0,0)""",
        (ipid, int(os.environ.get("MEDIA_TYPE", 8)), titles["Track " + tag], apid[artist], artists[artist], alpid[album], albums[album], apid[artist], artists[artist]))
    db.execute("insert into item_extra(item_pid,title,sort_title,disc_count,track_count,artwork_cache_id,location_type,location,extension,date_created,file_size,file_creator,file_type,num_dir_levels_file,num_dir_levels_lib,media_kind,date_modified,total_time_ms,store_item_id) values(?,?,?,1,1,0,0,?,?,?,?,0,0,2,2,1,?,3000,0)",
               (ipid, "Track " + tag, "Track " + tag, base, 3 if fn.endswith("mp3") else 2, now, sz, now))
    db.execute("insert into item_stats(item_pid,has_been_played,play_count_user,play_count_recent,skip_count_user,skip_count_recent,bookmark_time_ms,user_rating,hidden) values(?,0,0,0,0,0,0,0,0)", (ipid,))
db.commit(); print(len(rows), "items seeded")
