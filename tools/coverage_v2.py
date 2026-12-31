#!/usr/bin/env python3
"""Explicit shipped automation-to-CLAP map; exposure is not native equivalence."""
import json
from pathlib import Path
import re
ROOT=Path(__file__).resolve().parents[1]
# In shipped host order. None marks a genuinely absent independent control.
SYMBOLS='''BYPASS MAGNITUDE NOISE_AMOUNT WOBBLE_AMOUNT AMOUNT DIGITAL_AMOUNT SPACE_AMOUNT LOSS_AMOUNT ECHO_AMOUNT
NOISE_TONE NOISE_PRE_POST NOISE_FOLLOW NOISE_DUCK NOISE_FLUX NOISE_LOW NOISE_HIGH
WOBBLE_BALANCE WOBBLE_WOW_RATE WOBBLE_WOW_PERIOD WOBBLE_WOW_SYNC WOBBLE_STEREO WOBBLE_FLUTTER_RATE WOBBLE_FLUTTER_PERIOD WOBBLE_FLUTTER_SYNC WOBBLE_MORPH WOBBLE_WARP WOBBLE_MIX WOBBLE_FLUX WOBBLE_LOW WOBBLE_HIGH
CHARACTER OVERLOAD MIX FLUX LOW_HZ HIGH_HZ CUT
DIGITAL_BALANCE DIGITAL_SMOOTH DIGITAL_SPUTTER DIGITAL_DRIVE DIGITAL_MIX DIGITAL_FLUX DIGITAL_LOW DIGITAL_HIGH DIGITAL_CUT
SPACE_PAN SPACE_WIDTH SPACE_PREDELAY SPACE_DUCK SPACE_FLUX SPACE_LOW SPACE_HIGH
LOSS_BALANCE LOSS_DROPOUTS LOSS_STEREO LOSS_RATE LOSS_PERIOD LOSS_SYNC LOSS_MORPH LOSS_WARP LOSS_FILTER CODEC_DROPOUT_MODE CODEC_STRETCH CODEC_BLUR CODEC_MIX CODEC_FILTER_MODE LOSS_FLUX LOSS_LOW LOSS_HIGH
ECHO_SOLO ECHO_CLEAR ECHO_FEEDBACK ECHO_TIME_L ECHO_TIME_R ECHO_PERIOD_L ECHO_PERIOD_R ECHO_SYNC ECHO_SYNC_R ECHO_LINK ECHO_SCRUB ECHO_WIDTH ECHO_PING ECHO_DUCK ECHO_SMOOTH ECHO_GRAINS ECHO_PITCH ECHO_REVERSE ECHO_INVERT ECHO_FLUX ECHO_LOW ECHO_HIGH ECHO_WOBBLE ECHO_DISTORT ECHO_DIGITAL ECHO_SPACE ECHO_LOSS
INPUT_GAIN INPUT_WIDTH VARISPEED_RATE VARISPEED_RESYNC VARISPEED_MIX MASTER_EQ MASTER_LOW MASTER_HIGH MASTER_LOW_HARD MASTER_HIGH_HARD MASTER_TONE MASTER_TONE_MODE MASTER_COMPRESS OUTPUT_WIDTH OUTPUT_GAIN'''.split()
def generate():
 inv=json.loads((ROOT/'docs/re/v2-feature-inventory.json').read_text())
 header=(ROOT/'src/clap/distort_editor.h').read_text();body=header[header.index('    AMOUNT,'):header.index('    PARAM_COUNT,')]
 names=[x.strip() for x in re.sub(r'^#.*$','',body,flags=re.M).split(',') if x.strip()]
 ids={name:7000+i for i,name in enumerate(names)}
 assert len(SYMBOLS)==len(inv['automation']),(len(SYMBOLS),len(inv['automation']))
 rows=[]
 for i,(row,symbol) in enumerate(zip(inv['automation'],SYMBOLS)):
  assert symbol=='-' or symbol in ids,symbol
  rows.append(dict(original_index=i,name=row[0],model=row[1],clap_symbol=None if symbol=='-' else symbol,
   clap_id=ids.get(symbol),public_exposure='missing' if symbol=='-' else 'mapped',
   native_equivalence='requires per-feature evidence review',metadata=inv['config']['configParams'].get(row[1])))
 extra={'MacroNoiseEnable':'NOISE_ENABLE','MacroWobbleEnable':'WOBBLE_ENABLE','MacroDistEnable':'ENABLE',
  'MacroDigitalEnable':'DIGITAL_ENABLE','MacroSpaceEnable':'SPACE_ENABLE','MacroLossEnable':'LOSS_ENABLE',
  'MacroDelayEnable':'ECHO_ENABLE','Noise_NoiseType':'NOISE_TYPE','SpaceContainer/Space_Type':'SPACE_TYPE','LossContainer/Mode':'LOSS_MODE','Loop/LossContainer/Mode':'ECHO_LOSS_MODE',
  'MasterEQ/EQ_Post_Tone_Filter1_Ir':'TONE_FILTER_1_IR','MasterEQ/EQ_Post_Tone_Filter2_Ir':'TONE_FILTER_2_IR'}
 modelmap={r['model']:r['clap_symbol'] for r in rows if r['clap_symbol']};modelmap.update(extra)
 controls=[dict(model=k,metadata=v,clap_symbol=modelmap.get(k),clap_id=ids.get(modelmap.get(k)),
  classification='explicit_public_map' if k in modelmap else 'unmapped_or_internal_requires_classification')
  for k,v in inv['config']['configParams'].items()]
 return dict(scope='Explicit source-derived public correspondence; no claim that mapped controls match native DSP or that all unmapped config keys are user features.',
  original_host_automation=rows,config_declarations=controls,clap_ids=ids,
  missing_automation=[r['name'] for r in rows if r['public_exposure']=='missing'],
  known_shared_control_limits=[
   'Original normalized domains differ from some physical CLAP domains; metadata included for conversion audit'])
if __name__=='__main__':
 r=generate();p=ROOT/'docs/re/v2-control-coverage.json';p.write_text(json.dumps(r,indent=2,sort_keys=True)+'\n');print('Mapped',len(r['original_host_automation'])-len(r['missing_automation']),'of112 host declarations;',len(r['missing_automation']),'missing')
