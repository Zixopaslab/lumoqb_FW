#!/usr/bin/env python3
"""Maintainer: activate the README button using your registered Railway template URL."""
import argparse
import json
from pathlib import Path
import re
from urllib.parse import urlsplit,urlunsplit

START='<!-- railway-deploy-button:start -->'
END='<!-- railway-deploy-button:end -->'

def activate(root,url):
    parsed=urlsplit(url)
    if parsed.scheme!='https' or parsed.netloc!='railway.com' or not re.fullmatch(r'/(?:deploy|new/template)/[A-Za-z0-9_-]{3,100}/?',parsed.path):
        raise ValueError('Paste the registered template share URL: https://railway.com/deploy/YOUR_TEMPLATE or https://railway.com/new/template/YOUR_CODE')
    clean=urlunsplit(('https','railway.com',parsed.path.rstrip('/'),'',''))
    readme=root/'README.md';text=readme.read_text(encoding='utf-8')
    if text.count(START)!=1 or text.count(END)!=1:raise ValueError('README deployment button markers are missing or duplicated.')
    a=text.index(START)+len(START);b=text.index(END,a)
    block='\n[![Deploy your AI backend on Railway](https://railway.com/button.svg)]('+clean+')\n\nDeploy your own backend, enter your API key and personalize it in Railway.\nSee [the deployment guide](docs/DEPLOY_ON_RAILWAY.md) for the next steps.\n'
    config=root/'deploy/railway-template-settings.json';settings=json.loads(config.read_text(encoding='utf-8'));settings['deployUrl']=clean
    readme.write_bytes((text[:a]+block+text[b:]).encode('utf-8'))
    config.write_bytes((json.dumps(settings,indent=2)+'\n').encode('utf-8'))

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('url');args=parser.parse_args()
    try:activate(Path(__file__).resolve().parent.parent,args.url)
    except ValueError as error:parser.error(str(error))
    print('Railway deployment button activated. Review, commit and push the README and template settings.')
