"""HASH72 failures must not publish partial headers or accept a broken second block."""
import hashlib

import pytest
from iopenpod.itunesdb_writer.hash72 import _hash_extract, _hash_generate, write_hash72
from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd


def test_valid_hash_material_is_recovered():
    digest, iv, random = hashlib.sha1(b"database").digest(), bytes(range(16)), bytes(range(12))
    assert _hash_extract(_hash_generate(digest, iv, random), digest) == (iv, random)


def test_broken_second_ciphertext_block_is_rejected():
    digest = hashlib.sha1(b"database").digest()
    signature = bytearray(_hash_generate(digest, bytes(range(16)), bytes(range(12))))
    signature[45] ^= 1
    assert _hash_extract(bytes(signature), digest) is None


def test_hash_material_for_different_database_is_rejected():
    digest = hashlib.sha1(b"database").digest()
    signature = _hash_generate(digest, bytes(range(16)), bytes(range(12)))
    assert _hash_extract(signature, hashlib.sha1(b"different database").digest()) is None


def test_missing_hash_info_leaves_database_unchanged(tmp_path):
    source = bytearray(write_mhbd([], db_id=123, master_playlist_id=456, podcast_master_playlist_id=789))
    before = bytes(source)
    with pytest.raises(FileNotFoundError):
        write_hash72(source, str(tmp_path))
    assert source == before


@pytest.mark.parametrize("length", [108, 159])
def test_short_database_is_rejected_before_reading_material(tmp_path, length):
    source = bytearray(write_mhbd([], db_id=123, master_playlist_id=456, podcast_master_playlist_id=789)[:length])
    before = bytes(source)
    with pytest.raises(ValueError):
        write_hash72(source, str(tmp_path))
    assert source == before
